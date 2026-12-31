package io.prism.pocket

import java.util.IdentityHashMap

internal data class PdfPageSeed(
    val pool: PdfPool,
    val pageNum: Int?,
    val dict: PdfDict,
    val rotation: Int
)

internal data class XrefEntry(val kind: Int, val f1: Int, val f2: Int) // 0 free, 1 offset/gen, 2 objstm/index

/**
 * Bounded PDF object pool. Supports classic xref, xref streams, object streams,
 * incremental update chains, common stream filters, inherited page attributes,
 * and Standard Security Handler decryption (R2/R3 RC4 and R4 AESV2).
 */
internal class PdfPool(private val data: ByteArray, password: String?) {
    val encrypted: Boolean get() = decryptor != null
    internal val security: PdfSecurity? get() = decryptor
    internal val fileId: ByteArray get() = id0.copyOf()
    private val xref = HashMap<Int, XrefEntry>()
    private val trailerMap = HashMap<String, PdfObj>()
    private val cache = HashMap<Int, PdfObj>()
    private val rawCache = HashMap<Int, PdfObj>()
    private val objStmCache = HashMap<Int, Map<Int, PdfObj>>()
    private var decryptor: PdfSecurity? = null
    private var encryptNum: Int = -1
    private var id0: ByteArray = ByteArray(0)
    private var fallbackUsed = false
    private val maxPages = 20_000

    init {
        require(data.isNotEmpty()) { "Empty PDF" }
        var parsed = false
        val start = findStartXref()
        if (start != null) {
            parsed = runCatching { parseXref(start, HashSet()) }.isSuccess && xref.isNotEmpty()
        }
        if (!parsed || trailerMap["Root"] == null) {
            if (!fallbackUsed) {
                xref.clear()
                trailerMap.clear()
                fallbackScan()
            }
        }
        if (xref.isEmpty()) throw PdfParseException("No PDF objects found")
        if (trailerMap["Root"] == null) locateCatalogFallback()
        setupEncryption(password)
    }

    private fun findStartXref(): Int? {
        val needle = "startxref".toByteArray(Charsets.ISO_8859_1)
        var i = data.size - needle.size
        val floor = maxOf(0, data.size - 4096)
        while (i >= floor) {
            if (matchesAt(i, needle)) {
                val p = PdfParser(data, i + needle.size)
                return runCatching { p.skipWs(); p.readToken().toIntOrNull() }.getOrNull()
            }
            i--
        }
        return null
    }

    private fun matchesAt(offset: Int, pattern: ByteArray): Boolean {
        if (offset < 0 || offset + pattern.size > data.size) return false
        for (i in pattern.indices) if (data[offset + i] != pattern[i]) return false
        return true
    }

    private fun parseXref(offset: Int, visited: MutableSet<Int>) {
        require(offset in 0 until data.size) { "Invalid xref offset" }
        if (!visited.add(offset)) return
        val p = PdfParser(data, offset)
        p.skipWs()
        if (p.startsWith("xref")) {
            p.pos += 4
            while (true) {
                p.skipWs()
                if (p.startsWith("trailer")) {
                    p.pos += 7
                    val t = p.parseObject() as? PdfDict ?: break
                    mergeTrailer(t)
                    val xrefStm = (t["XRefStm"] as? PdfNumber)?.int
                    if (xrefStm != null) runCatching { parseXref(xrefStm, visited) }
                    val prev = (t["Prev"] as? PdfNumber)?.int
                    if (prev != null) parseXref(prev, visited)
                    break
                }
                val start = p.readIntToken()
                val count = p.readIntToken()
                require(start >= 0 && count in 0..5_000_000) { "Invalid xref subsection" }
                for (i in 0 until count) {
                    val off = p.readIntToken()
                    val gen = p.readIntToken()
                    val flag = p.readToken()
                    xref.putIfAbsent(start + i, if (flag == "n") XrefEntry(1, off, gen) else XrefEntry(0, 0, 0))
                }
            }
        } else {
            val parsed = parseIndirect(offset) ?: error("Invalid xref stream")
            val stream = parsed.second as? PdfStream ?: error("Xref stream expected")
            val dict = stream.dict
            val w = (dict["W"] as? PdfArray)?.items?.map { (it as? PdfNumber)?.int ?: 0 }
                ?: error("Xref stream missing W")
            require(w.size == 3 && w.all { it in 0..8 }) { "Invalid xref stream widths" }
            val decoded = PdfFilters.decode(stream.raw, dict["Filter"], dict["DecodeParms"]) { null }
            val size = (dict["Size"] as? PdfNumber)?.int ?: 0
            val index = (dict["Index"] as? PdfArray)?.items?.map { (it as? PdfNumber)?.int ?: 0 }
                ?: listOf(0, size)
            require(index.size % 2 == 0) { "Invalid xref index" }
            val entrySize = w[0] + w[1] + w[2]
            if (entrySize <= 0) return
            var pos = 0
            for (r in 0 until index.size step 2) {
                val start = index[r]
                val count = index[r + 1]
                require(start >= 0 && count in 0..5_000_000) { "Invalid xref stream range" }
                for (i in 0 until count) {
                    if (pos + entrySize > decoded.size) break
                    fun field(width: Int): Int {
                        var v = 0
                        repeat(width) { v = (v shl 8) or (decoded[pos++].toInt() and 255) }
                        return v
                    }
                    val type = if (w[0] == 0) 1 else field(w[0])
                    val f2 = field(w[1])
                    val f3 = field(w[2])
                    val num = start + i
                    when (type) {
                        0 -> xref.putIfAbsent(num, XrefEntry(0, 0, 0))
                        1 -> xref.putIfAbsent(num, XrefEntry(1, f2, f3))
                        2 -> xref.putIfAbsent(num, XrefEntry(2, f2, f3))
                    }
                }
                if (pos >= decoded.size) break
            }
            mergeTrailer(dict)
            val prev = (dict["Prev"] as? PdfNumber)?.int
            if (prev != null) parseXref(prev, visited)
        }
    }

    private fun mergeTrailer(t: PdfDict) {
        for ((k, v) in t.map) trailerMap.putIfAbsent(k, v)
    }

    private fun fallbackScan() {
        fallbackUsed = true
        if (data.size > 64 shl 20) throw PdfParseException("PDF is too large for recovery scan")
        val text = String(data, Charsets.ISO_8859_1)
        val regex = Regex("(?m)(?:^|[\\r\\n])[ \\t]*(\\d{1,7})[ \\t]+(\\d{1,5})[ \\t]+obj\\b")
        for (m in regex.findAll(text)) {
            val num = m.groupValues[1].toIntOrNull() ?: continue
            val rel = m.value.indexOf(m.groupValues[1])
            val off = m.range.first + rel
            if (off in 0 until data.size) xref.putIfAbsent(num, XrefEntry(1, off, m.groupValues[2].toIntOrNull() ?: 0))
        }
        val trailerIdx = text.lastIndexOf("trailer")
        if (trailerIdx >= 0) {
            runCatching {
                val p = PdfParser(data, trailerIdx + 7)
                val d = p.parseObject() as? PdfDict
                if (d != null) mergeTrailer(d)
            }
        }
    }

    private fun locateCatalogFallback() {
        val limit = minOf(xref.size, 20000)
        var checked = 0
        for (num in xref.keys.toList()) {
            if (checked++ > limit) break
            val v = runCatching { objectFor(num, false, HashSet()) }.getOrNull()
            val d = v as? PdfDict
            if (d?.name("Type") == "Catalog") {
                trailerMap["Root"] = PdfRef(num, 0)
                return
            }
        }
    }

    private fun setupEncryption(password: String?) {
        val encObj = trailerMap["Encrypt"]
        if (encObj == null || encObj is PdfNull) return
        val encDict: PdfDict
        if (encObj is PdfRef) {
            encryptNum = encObj.num
            val raw = objectFor(encObj.num, true, HashSet()) as? PdfDict
                ?: error("Missing encryption dictionary")
            encDict = raw
        } else if (encObj is PdfDict) {
            encryptNum = -1
            encDict = encObj
        } else return
        val idArray = trailerMap["ID"] as? PdfArray
        val idString = idArray?.items?.firstOrNull() as? PdfString
        id0 = idString?.bytes ?: ByteArray(0)
        decryptor = PdfSecurity.open(encDict.map, id0, password)
    }

    private fun resolveLengthRaw(ref: PdfRef): Int? {
        val e = xref[ref.num] ?: return null
        if (e.kind != 1) return null
        return runCatching {
            val p = PdfParser(data, e.f1)
            p.readIntToken(); p.readIntToken(); p.requireKeyword("obj")
            (p.parseObject() as? PdfNumber)?.int
        }.getOrNull()
    }

    private fun parseIndirect(offset: Int): Pair<Int, PdfObj>? {
        if (offset !in 0 until data.size) return null
        val p = PdfParser(data, offset)
        val num = p.readIntToken()
        p.readIntToken() // generation
        p.requireKeyword("obj")
        val value = p.parseObject()
        if (value is PdfDict) {
            p.skipWs()
            if (p.consumeKeyword("stream")) {
                var streamPos = p.pos
                if (streamPos < data.size && data[streamPos].toInt() == 13) streamPos++
                if (streamPos < data.size && data[streamPos].toInt() == 10) streamPos++
                val dataStart = streamPos
                val declared = (value["Length"] as? PdfNumber)?.int
                    ?: (value["Length"] as? PdfRef)?.let { resolveLengthRaw(it) }
                var endData = -1
                if (declared != null && declared >= 0 && dataStart + declared <= data.size &&
                    followedByEndstream(dataStart + declared)) {
                    endData = dataStart + declared
                }
                if (endData < 0) {
                    val idx = indexOfBytes(dataStart, "endstream")
                    endData = if (idx >= 0) idx else data.size
                    if (endData > dataStart && data[endData - 1].toInt() == 10) endData--
                    if (endData > dataStart && data[endData - 1].toInt() == 13) endData--
                }
                return num to PdfStream(value, data.copyOfRange(dataStart, endData))
            }
        }
        return num to value
    }

    private fun followedByEndstream(pos: Int): Boolean {
        var i = pos
        while (i < data.size && (data[i].toInt() == 13 || data[i].toInt() == 10)) i++
        val pattern = "endstream".toByteArray(Charsets.ISO_8859_1)
        return matchesAt(i, pattern)
    }

    private fun indexOfBytes(from: Int, token: String): Int {
        val pattern = token.toByteArray(Charsets.ISO_8859_1)
        var i = from
        val last = data.size - pattern.size
        while (i <= last) {
            if (data[i] == pattern[0]) {
                var ok = true
                for (k in 1 until pattern.size) if (data[i + k] != pattern[k]) { ok = false; break }
                if (ok) return i
            }
            i++
        }
        return -1
    }

    fun obj(num: Int): PdfObj? = objectFor(num, false, HashSet())

    private fun objectFor(num: Int, raw: Boolean, guard: MutableSet<Int>): PdfObj? {
        if (raw) rawCache[num]?.let { return it } else cache[num]?.let { return it }
        val entry = xref[num] ?: return null
        if (entry.kind == 0) return null
        if (!guard.add(num)) return null
        try {
            if (entry.kind == 2) {
                val map = loadObjectStream(entry.f1, guard) ?: return null
                val v = map[num] ?: PdfNull
                cache[num] = v
                return v
            }
            val parsed = parseIndirect(entry.f1) ?: return null
            val objNum = parsed.first
            var value = parsed.second
            if (raw) {
                rawCache[num] = value
                return value
            }
            if (decryptor != null && objNum != encryptNum) {
                value = decryptValue(value, objNum, entry.f2)
            }
            cache[num] = value
            if (objNum != num) cache[objNum] = value
            return value
        } finally {
            guard.remove(num)
        }
    }

    private fun decryptValue(value: PdfObj, objNum: Int, gen: Int): PdfObj {
        val sec = decryptor ?: return value
        return when (value) {
            is PdfString -> PdfString(sec.decrypt(value.bytes, objNum, gen))
            is PdfArray -> PdfArray(value.items.mapTo(ArrayList()) { decryptValue(it, objNum, gen) }.toMutableList())
            is PdfDict -> PdfDict(LinkedHashMap<String, PdfObj>().apply {
                for ((k, v) in value.map) put(k, decryptValue(v, objNum, gen))
            })
            is PdfStream -> {
                val d = decryptValue(value.dict, objNum, gen) as PdfDict
                val type = d.name("Type")
                val skip = type == "XRef" || (!sec.encryptMetadata && type == "Metadata")
                val raw = if (skip) value.raw else sec.decrypt(value.raw, objNum, gen)
                PdfStream(d, raw)
            }
            else -> value
        }
    }

    private fun loadObjectStream(stmNum: Int, guard: MutableSet<Int>): Map<Int, PdfObj>? {
        objStmCache[stmNum]?.let { return it }
        if (!guard.add(stmNum)) return null
        try {
            val stream = objectFor(stmNum, false, guard) as? PdfStream ?: return null
            val data = PdfFilters.decode(stream.raw, stream.dict["Filter"], stream.dict["DecodeParms"]) { ref ->
                if (ref is PdfRef) null else ref
            }
            val n = (stream.dict["N"] as? PdfNumber)?.int ?: 0
            val first = (stream.dict["First"] as? PdfNumber)?.int ?: 0
            require(n in 0..500_000 && first in 0..data.size) { "Invalid object stream" }
            val header = PdfParser(data)
            val entries = ArrayList<Pair<Int, Int>>(n)
            repeat(n) {
                header.skipWs()
                val num = header.readIntToken()
                val off = header.readIntToken()
                entries.add(num to off)
            }
            val out = HashMap<Int, PdfObj>(n * 2)
            for ((num, off) in entries) {
                val at = first + off
                if (at !in 0 until data.size) continue
                val p = PdfParser(data, at)
                runCatching { out[num] = p.parseObject() }
            }
            objStmCache[stmNum] = out
            return out
        } catch (_: Exception) {
            return null
        } finally {
            guard.remove(stmNum)
        }
    }

    fun resolve(obj: PdfObj?): PdfObj? {
        var cur = obj
        var guard = 0
        while (cur is PdfRef && guard++ < 32) cur = obj(cur.num)
        return if (guard >= 32) null else cur
    }

    fun catalog(): PdfDict? = resolve(trailerMap["Root"]) as? PdfDict

    fun metadata(): PdfMetadata {
        val info = resolve(trailerMap["Info"]) as? PdfDict
        fun field(key: String): String = decodeText(resolve(info?.get(key)))
        return PdfMetadata(
            title = field("Title"),
            author = field("Author"),
            subject = field("Subject"),
            keywords = field("Keywords"),
            creator = field("Creator").ifBlank { field("Producer") }
        )
    }

    private fun decodeText(obj: PdfObj?): String {
        val bytes = (obj as? PdfString)?.bytes ?: return ""
        if (bytes.size >= 2 && bytes[0].toInt() == 0xFE && bytes[1].toInt() == 0xFF)
            return String(bytes, 2, bytes.size - 2, Charsets.UTF_16BE)
        if (bytes.size >= 2 && bytes[0].toInt() == 0xFF && bytes[1].toInt() == 0xFE)
            return String(bytes, 2, bytes.size - 2, Charsets.UTF_16LE)
        if (bytes.size >= 3 && bytes[0].toInt() == 0xEF && bytes[1].toInt() == 0xBB && bytes[2].toInt() == 0xBF)
            return String(bytes, 3, bytes.size - 3, Charsets.UTF_8)
        return String(bytes, Charsets.ISO_8859_1)
    }

    private fun numberArray(obj: PdfObj?): PdfArray? {
        val resolved = resolve(obj)
        if (resolved !is PdfArray || resolved.items.size != 4) return null
        val nums = ArrayList<Double>(4)
        for (item in resolved.items) {
            val n = (resolve(item) as? PdfNumber)?.value ?: return null
            nums.add(n)
        }
        return PdfArray(nums.mapTo(ArrayList()) { PdfNumber(it) })
    }

    private fun clampCrop(crop: PdfArray, media: PdfArray): PdfArray? {
        fun v(arr: PdfArray, i: Int): Double? = (arr.items.getOrNull(i) as? PdfNumber)?.value
        val mx0 = v(media, 0) ?: return null; val my0 = v(media, 1) ?: return null
        val mx1 = v(media, 2) ?: return null; val my1 = v(media, 3) ?: return null
        val cx0 = v(crop, 0) ?: return null; val cy0 = v(crop, 1) ?: return null
        val cx1 = v(crop, 2) ?: return null; val cy1 = v(crop, 3) ?: return null
        val x0 = maxOf(mx0, minOf(cx0, cx1)); val x1 = minOf(mx1, maxOf(cx0, cx1))
        val y0 = maxOf(my0, minOf(cy0, cy1)); val y1 = minOf(my1, maxOf(cy0, cy1))
        if (x1 - x0 < 1.0 || y1 - y0 < 1.0) return null
        return PdfArray(mutableListOf(PdfNumber(x0), PdfNumber(y0), PdfNumber(x1), PdfNumber(y1)))
    }

    fun loadPages(): List<PdfPageSeed> {
        val catalog = catalog() ?: throw PdfParseException("Missing PDF catalog")
        val root = catalog["Pages"] ?: throw PdfParseException("Catalog has no page tree")
        val out = ArrayList<PdfPageSeed>()
        val visited = HashSet<Int>()

        data class Inherited(val media: PdfArray?, val crop: PdfArray?, val rotation: Int, val resources: PdfObj?)

        fun walk(nodeRef: PdfObj, parent: Inherited, depth: Int) {
            if (depth > 64) throw PdfParseException("Page tree too deep")
            val refNum = (nodeRef as? PdfRef)?.num
            if (refNum != null && !visited.add(refNum)) return
            val node = resolve(nodeRef) as? PdfDict ?: return
            val ownMedia = numberArray(node["MediaBox"])
            val ownCrop = numberArray(node["CropBox"])
            val ownRot = (resolve(node["Rotate"]) as? PdfNumber)?.int
            val ownRes = node["Resources"]?.let { resolve(it) }
            val merged = Inherited(
                ownMedia ?: parent.media,
                ownCrop ?: parent.crop,
                ownRot ?: parent.rotation,
                ownRes ?: parent.resources
            )
            val kids = resolve(node["Kids"]) as? PdfArray
            val type = node.name("Type")
            if (kids != null && (type == "Pages" || type == null)) {
                for (k in kids.items) {
                    walk(k, merged, depth + 1)
                    require(out.size <= maxPages) { "PDF exceeds the 20,000 page limit" }
                }
                return
            }
            if (type != "Page" && node["Contents"] == null && node["MediaBox"] == null && merged.media == null) return
            val media = merged.media?.let { PdfArray(it.items.toMutableList()) }
                ?: PdfArray(mutableListOf(PdfNumber(0.0), PdfNumber(0.0), PdfNumber(612.0), PdfNumber(792.0)))
            verifyMedia(media)
            val crop = merged.crop?.let { clampCrop(PdfArray(it.items.toMutableList()), media) }
            val rot = normalizeRotation(merged.rotation)
            val dict = node.copy()
            dict.map.remove("Parent")
            dict["Type"] = PdfName("Page")
            dict["MediaBox"] = media
            if (crop != null) dict["CropBox"] = crop else dict.map.remove("CropBox")
            dict["Resources"] = when (val res = merged.resources) {
                null -> PdfDict()
                is PdfDict -> res
                else -> res
            }
            if (rot != 0) dict["Rotate"] = PdfNumber(rot.toDouble()) else dict.map.remove("Rotate")
            out.add(PdfPageSeed(this, refNum, dict, rot))
        }

        walk(root, Inherited(null, null, 0, null), 0)
        return out
    }

    private fun verifyMedia(media: PdfArray) {
        val nums = media.items.map { (it as? PdfNumber)?.value } // may contain refs; rare
        val values = if (nums.all { it != null }) nums.map { it!! } else {
            media.items.map { (resolve(it) as? PdfNumber)?.value ?: 0.0 }
        }
        val w = kotlin.math.abs(values[2] - values[0])
        val h = kotlin.math.abs(values[3] - values[1])
        require(w in 1.0..200_000.0 && h in 1.0..200_000.0) { "Invalid PDF page size" }
    }

    fun loadBookmarks(pageIndexByRef: Map<Int, Int>): List<PdfBookmark> {
        val catalog = catalog() ?: return emptyList()
        val outlines = resolve(catalog["Outlines"]) as? PdfDict ?: return emptyList()
        val result = ArrayList<PdfBookmark>()
        val seen = IdentityHashMap<PdfDict, Boolean>()
        var node = resolve(outlines["First"]) as? PdfDict
        var guard = 0
        while (node != null && guard++ < 2000) {
            if (seen.put(node, true) != null) break
            val title = decodeText(resolve(node["Title"])).trim()
            var page: Int? = null
            val dest = resolve(node["Dest"])
            if (dest is PdfArray) {
                val first = dest.items.firstOrNull()
                if (first is PdfRef) page = pageIndexByRef[first.num]
            } else {
                val action = resolve(node["A"]) as? PdfDict
                val d = resolve(action?.get("D"))
                if (d is PdfArray) {
                    val first = d.items.firstOrNull()
                    if (first is PdfRef) page = pageIndexByRef[first.num]
                }
            }
            if (title.isNotBlank() && page != null && page in 0 until maxPages)
                result.add(PdfBookmark(title, page))
            node = resolve(node["Next"]) as? PdfDict
        }
        return result
    }

    companion object {
        fun normalizeRotation(value: Int): Int {
            val m = ((value % 360) + 360) % 360
            return ((m + 45) / 90 % 4) * 90
        }
    }
}
