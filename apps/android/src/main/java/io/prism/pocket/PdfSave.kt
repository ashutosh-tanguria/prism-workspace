package io.prism.pocket

import androidx.compose.ui.geometry.Offset
import java.io.ByteArrayOutputStream
import java.security.SecureRandom
import java.text.SimpleDateFormat
import java.util.Date
import java.util.IdentityHashMap
import java.util.Locale
import java.util.TimeZone
import kotlin.math.cos
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin

/** Rewrites an edited page graph into a clean, bounded PDF with optional compression/encryption. */
internal object PdfSave {
    fun write(editor: PdfEditor, compress: Boolean, removeEncryption: Boolean,
              newUserPassword: String?, newOwnerPassword: String?): ByteArray {
        val randomId = ByteArray(16).also { SecureRandom().nextBytes(it) }
        val inherited = editor.inheritedId.takeIf { it.size == 16 }
        val security: PdfSecurity?
        val id: ByteArray
        when {
            newUserPassword != null || newOwnerPassword != null -> {
                val user = newUserPassword.orEmpty()
                val owner = newOwnerPassword?.takeIf { it.isNotEmpty() } ?: user
                if (user.isEmpty() && owner.isEmpty()) {
                    security = null; id = randomId
                } else {
                    security = PdfSecurity.create(user, owner, randomId)
                    id = randomId
                }
            }
            !removeEncryption && editor.inheritedSecurity != null && inherited != null -> {
                security = editor.inheritedSecurity; id = inherited.copyOf()
            }
            else -> { security = null; id = randomId }
        }
        return Builder(compress).build(editor, security, id)
    }

    private class Builder(private val compress: Boolean) {
        private val objects = HashMap<Int, PdfObj>()
        private var nextNum = 1
        private val remap = IdentityHashMap<PdfPool, HashMap<Int, Int>>()
        private val fontRefs = HashMap<Boolean, PdfRef>()
        private var resourceCounter = 0

        fun allocNum(): Int = nextNum++

        fun addObject(obj: PdfObj): PdfRef {
            val n = allocNum()
            objects[n] = obj
            return PdfRef(n, 0)
        }

        fun resolveLocal(obj: PdfObj?): PdfObj? {
            var cur = obj
            var guard = 0
            while (cur is PdfRef && guard++ < 32) cur = objects[cur.num]
            return cur
        }

        private fun importRef(pool: PdfPool, ref: PdfRef): PdfObj {
            val map = remap.getOrPut(pool) { HashMap() }
            map[ref.num]?.let { return PdfRef(it, 0) }
            val source = pool.obj(ref.num) ?: return PdfNull
            val newNum = allocNum()
            map[ref.num] = newNum
            objects[newNum] = PdfNull
            objects[newNum] = importValue(pool, source)
            return PdfRef(newNum, 0)
        }

        private fun importValue(pool: PdfPool, value: PdfObj): PdfObj = when (value) {
            is PdfRef -> importRef(pool, value)
            is PdfArray -> PdfArray(value.items.mapTo(ArrayList()) { importValue(pool, it) }.toMutableList())
            is PdfDict -> PdfDict(LinkedHashMap<String, PdfObj>().apply {
                for ((k, v) in value.map) put(k, importValue(pool, v))
            })
            is PdfStream -> PdfStream(importValue(pool, value.dict) as PdfDict, value.raw.copyOf())
            is PdfString -> PdfString(value.bytes.copyOf())
            else -> value
        }

        fun build(editor: PdfEditor, security: PdfSecurity?, id: ByteArray): ByteArray {
            require(editor.pages.isNotEmpty()) { "A PDF needs at least one page" }
            val pagesNum = allocNum()
            objects[pagesNum] = PdfNull
            val pagesRef = PdfRef(pagesNum, 0)
            val pageRefs = ArrayList<PdfRef>(editor.pages.size)
            for (entry in editor.pages) {
                val pool = findPoolFor(entry)
                val pageNum = allocNum()
                objects[pageNum] = PdfNull
                val pageRef = PdfRef(pageNum, 0)
                val pageDict = PdfDict(LinkedHashMap())
                for ((k, v) in entry.dict.map) {
                    if (k == "Parent" || k == "Type" || k == "Rotate") continue
                    pageDict[k] = importValue(pool, v)
                }
                pageDict["Type"] = PdfName("Page")
                pageDict["Parent"] = pagesRef
                if (pageDict["MediaBox"] !is PdfArray)
                    pageDict["MediaBox"] = PdfArray(mutableListOf(
                        PdfNumber(0.0), PdfNumber(0.0), PdfNumber(612.0), PdfNumber(792.0)))
                if (entry.rotation != 0) pageDict["Rotate"] = PdfNumber(entry.rotation.toDouble())
                else pageDict.map.remove("Rotate")
                if (pageDict["Resources"] !is PdfDict) pageDict["Resources"] = PdfDict()
                val content = ByteArrayOutputStream()
                for (overlay in entry.overlays) appendOverlay(overlay, entry, pageDict, content)
                val annotRefs = ArrayList<PdfRef>()
                for (annotation in entry.annotations)
                    annotRefs.add(addAnnotation(annotation, entry, pageDict, pageRef))
                if (annotRefs.isNotEmpty()) appendAnnots(pageDict, annotRefs)
                if (content.size() > 0) appendContent(pageDict, content.toByteArray())
                objects[pageNum] = pageDict
                pageRefs.add(pageRef)
            }
            objects[pagesNum] = PdfDict(linkedMapOf(
                "Type" to PdfName("Pages"),
                "Kids" to PdfArray(pageRefs.toMutableList()),
                "Count" to PdfNumber(pageRefs.size.toDouble())
            ))
            val catalog = PdfDict(linkedMapOf(
                "Type" to PdfName("Catalog"),
                "Pages" to pagesRef
            ))
            val validBookmarks = editor.bookmarks.filter { it.page in pageRefs.indices }
            if (validBookmarks.isNotEmpty()) {
                val outlinesRef = writeOutlines(validBookmarks, pageRefs)
                catalog["Outlines"] = outlinesRef
                catalog["PageMode"] = PdfName("UseOutlines")
            }
            val catalogRef = addObject(catalog)
            val infoRef = writeInfo(editor.metadata)
            var encryptRef: PdfRef? = null
            var encryptNum = -1
            if (security != null) {
                encryptNum = allocNum()
                encryptRef = PdfRef(encryptNum, 0)
                objects[encryptNum] = buildEncryptDict(security)
            }
            if (compress) compressStreams()
            return serialize(catalogRef, infoRef, id, security, encryptNum, encryptRef)
        }

        private fun findPoolFor(entry: PdfPageEntry): PdfPool =
            entry.source ?: throw PdfParseException("Page source is unavailable")

        private fun writeInfo(metadata: PdfMetadata): PdfRef {
            val now = SimpleDateFormat("'D:'yyyyMMddHHmmss'Z'", Locale.US).apply {
                timeZone = TimeZone.getTimeZone("UTC")
            }.format(Date())
            fun text(s: String): PdfString = pdfText(s)
            val map = LinkedHashMap<String, PdfObj>()
            map["Producer"] = text("PRISM Pocket")
            map["Creator"] = text(metadata.creator.ifBlank { "PRISM Pocket" })
            map["CreationDate"] = text(now)
            map["ModDate"] = text(now)
            map["Title"] = text(metadata.title)
            map["Author"] = text(metadata.author)
            map["Subject"] = text(metadata.subject)
            map["Keywords"] = text(metadata.keywords)
            return addObject(PdfDict(map))
        }

        private fun writeOutlines(bookmarks: List<PdfBookmark>, pageRefs: List<PdfRef>): PdfRef {
            val valid = bookmarks.filter { it.page in pageRefs.indices }.take(500)
            val rootNum = allocNum()
            val rootRef = PdfRef(rootNum, 0)
            val itemNums = valid.map { allocNum() }
            for ((i, b) in valid.withIndex()) {
                val map = LinkedHashMap<String, PdfObj>()
                map["Title"] = pdfText(b.title.ifBlank { "Page ${b.page + 1}" })
                map["Parent"] = rootRef
                if (i > 0) map["Prev"] = PdfRef(itemNums[i - 1], 0)
                if (i + 1 < itemNums.size) map["Next"] = PdfRef(itemNums[i + 1], 0)
                map["Dest"] = PdfArray(mutableListOf(pageRefs[b.page], PdfName("Fit")))
                objects[itemNums[i]] = PdfDict(map)
            }
            objects[rootNum] = PdfDict(linkedMapOf(
                "Type" to PdfName("Outlines"),
                "First" to PdfRef(itemNums.first(), 0),
                "Last" to PdfRef(itemNums.last(), 0),
                "Count" to PdfNumber(valid.size.toDouble())
            ))
            return rootRef
        }

        private fun buildEncryptDict(sec: PdfSecurity): PdfDict {
            val map = LinkedHashMap<String, PdfObj>()
            map["Filter"] = PdfName("Standard")
            if (sec.useAes) {
                map["V"] = PdfNumber(4.0); map["R"] = PdfNumber(4.0)
                map["Length"] = PdfNumber(128.0); map["P"] = PdfNumber(sec.permissions.toDouble())
                map["CF"] = PdfDict(linkedMapOf(
                    "StdCF" to PdfDict(linkedMapOf(
                        "CFM" to PdfName("AESV2"), "AuthEvent" to PdfName("DocOpen"),
                        "Length" to PdfNumber(16.0)
                    ))
                ))
                map["StmF"] = PdfName("StdCF"); map["StrF"] = PdfName("StdCF")
            } else {
                map["V"] = PdfNumber(if (sec.revision >= 3) 2.0 else 1.0)
                map["R"] = PdfNumber(sec.revision.toDouble())
                map["Length"] = PdfNumber(sec.keyLength.toDouble())
                map["P"] = PdfNumber(sec.permissions.toDouble())
            }
            map["O"] = PdfString(sec.o.copyOf())
            map["U"] = PdfString(sec.u.copyOf())
            return PdfDict(map)
        }

        private fun compressStreams() {
            for ((num, obj) in objects.entries.toList()) {
                if (obj !is PdfStream) continue
                val filter = resolveLocal(obj.dict["Filter"])
                val filterName = when (filter) {
                    is PdfName -> filter.name
                    is PdfArray -> (resolveLocal(filter.items.firstOrNull()) as? PdfName)?.name
                    else -> null
                }
                if (filterName != null && filterName != "FlateDecode" && filterName != "Fl") continue
                val decoded = runCatching {
                    if (filterName == null) obj.raw
                    else PdfFilters.decode(obj.raw, filter, obj.dict["DecodeParms"]) { resolveLocal(it) }
                }.getOrNull() ?: continue
                val compressed = PdfFilters.encodeFlate(decoded)
                if (compressed.size < obj.raw.size || filterName == null) {
                    val dict = obj.dict.copy()
                    dict["Filter"] = PdfName("FlateDecode")
                    dict.map.remove("DecodeParms")
                    objects[num] = PdfStream(dict, compressed)
                }
            }
        }

        private fun serialize(root: PdfRef, info: PdfRef, id: ByteArray,
                              security: PdfSecurity?, encryptNum: Int, encryptRef: PdfRef?): ByteArray {
            val maxObj = maxOf(nextNum - 1, objects.keys.maxOrNull() ?: 0)
            for (n in 1..maxObj) if (!objects.containsKey(n)) objects[n] = PdfNull
            val out = ByteArrayOutputStream()
            fun ascii(s: String) { out.write(s.toByteArray(Charsets.ISO_8859_1)) }
            ascii("%PDF-1.7\n")
            out.write(byteArrayOf(0x25, 0xE2.toByte(), 0xE3.toByte(), 0xCF.toByte(), 0xD3.toByte(), 0x0A))
            val offsets = IntArray(maxObj + 1)
            for (n in 1..maxObj) {
                offsets[n] = out.size()
                ascii("$n 0 obj\n")
                writeObject(out, objects[n] ?: PdfNull, n, security, encryptNum)
                ascii("\nendobj\n")
            }
            val xref = out.size()
            ascii("xref\n0 ${maxObj + 1}\n0000000000 65535 f \n")
            for (n in 1..maxObj) ascii(String.format(Locale.US, "%010d 00000 n \n", offsets[n]))
            val trailer = StringBuilder("trailer\n<< /Size ${maxObj + 1} /Root ${root.num} 0 R /Info ${info.num} 0 R")
            if (encryptRef != null) trailer.append(" /Encrypt ${encryptRef.num} 0 R")
            trailer.append(" /ID [<${PdfBytes.hex(id)}><${PdfBytes.hex(id)}>] >>\nstartxref\n$xref\n%%EOF\n")
            ascii(trailer.toString())
            return out.toByteArray()
        }

        private fun writeObject(out: ByteArrayOutputStream, obj: PdfObj, objNum: Int,
                                security: PdfSecurity?, encryptNum: Int) {
            fun ascii(s: String) { out.write(s.toByteArray(Charsets.ISO_8859_1)) }
            fun writeValue(v: PdfObj, encryptStrings: Boolean) {
                when (v) {
                    is PdfName -> ascii("/" + encodeName(v.name))
                    is PdfString -> {
                        val bytes = if (security != null && encryptStrings && objNum != encryptNum)
                            security.encrypt(v.bytes, objNum, 0) else v.bytes
                        ascii("<${PdfBytes.hex(bytes)}>")
                    }
                    is PdfNumber -> ascii(formatNumber(v.value))
                    is PdfBool -> ascii(if (v.value) "true" else "false")
                    is PdfNull -> ascii("null")
                    is PdfRef -> ascii("${v.num} ${v.gen} R")
                    is PdfArray -> {
                        ascii("[")
                        for ((i, item) in v.items.withIndex()) {
                            if (i > 0) ascii(" ")
                            writeValue(item, encryptStrings)
                        }
                        ascii("]")
                    }
                    is PdfDict -> {
                        ascii("<<")
                        for ((k, item) in v.map) {
                            ascii(" /" + encodeName(k) + " ")
                            writeValue(item, encryptStrings)
                        }
                        ascii(" >>")
                    }
                    is PdfStream -> {
                        val raw = if (security != null && objNum != encryptNum)
                            security.encrypt(v.raw, objNum, 0) else v.raw
                        val dict = v.dict.copy()
                        dict["Length"] = PdfNumber(raw.size.toDouble())
                        writeValue(dict, encryptStrings)
                        ascii("\nstream\n")
                        out.write(raw)
                        ascii("\nendstream")
                    }
                }
            }
            if (obj is PdfStream) {
                // Stream dictionaries are written with strings encrypted, then raw data.
                writeValue(obj, true)
            } else if (obj is PdfDict) {
                writeValue(obj, true)
            } else {
                writeValue(obj, true)
            }
        }

        private fun formatNumber(value: Double): String {
            if (!value.isFinite()) return "0"
            if (value == value.toLong().toDouble() && kotlin.math.abs(value) < 1e12)
                return value.toLong().toString()
            val s = String.format(Locale.US, "%.6f", value)
            val trimmed = s.trimEnd('0').trimEnd('.')
            return if (trimmed == "-0" || trimmed.isEmpty()) "0" else trimmed
        }

        private fun encodeName(name: String): String {
            val bytes = name.toByteArray(Charsets.ISO_8859_1)
            val out = StringBuilder(bytes.size)
            for (b in bytes) {
                val c = b.toInt() and 255
                val safe = c in 0x21..0x7E && c != 35 && c != 37 && c != 40 && c != 41 &&
                    c != 47 && c != 60 && c != 62 && c != 91 && c != 93 && c != 123 && c != 125
                if (safe) out.append(c.toChar()) else out.append('#').append("%02x".format(c))
            }
            return out.toString()
        }

        private fun pdfText(text: String): PdfString {
            val out = ByteArrayOutputStream()
            out.write(0xFE); out.write(0xFF)
            for (ch in text) {
                out.write(ch.code shr 8); out.write(ch.code and 255)
            }
            return PdfString(out.toByteArray())
        }

        private fun resources(pageDict: PdfDict): PdfDict {
            val res = resolveLocal(pageDict["Resources"]) as? PdfDict
                ?: PdfDict().also { pageDict["Resources"] = it }
            return res
        }

        private fun ensureCategory(res: PdfDict, category: String): PdfDict {
            val raw = res[category]
            val existing = when (raw) {
                is PdfRef -> resolveLocal(raw) as? PdfDict
                is PdfDict -> raw
                else -> null
            }
            if (existing != null) return existing
            val fresh = PdfDict()
            res[category] = fresh
            return fresh
        }

        private fun uniqueName(): String = "Prism${++resourceCounter}"

        private fun registerFont(res: PdfDict, bold: Boolean): String {
            val ref = fontRefs.getOrPut(bold) {
                addObject(PdfDict(linkedMapOf(
                    "Type" to PdfName("Font"),
                    "Subtype" to PdfName("Type1"),
                    "BaseFont" to PdfName(if (bold) "Helvetica-Bold" else "Helvetica"),
                    "Encoding" to PdfName("WinAnsiEncoding")
                )))
            }
            val fonts = ensureCategory(res, "Font")
            val name = uniqueName()
            fonts[name] = ref
            return name
        }

        private fun registerGState(res: PdfDict, opacity: Float, blend: String? = null): String {
            val map = LinkedHashMap<String, PdfObj>()
            map["Type"] = PdfName("ExtGState")
            map["ca"] = PdfNumber(opacity.toDouble().coerceIn(0.0, 1.0))
            map["CA"] = PdfNumber(opacity.toDouble().coerceIn(0.0, 1.0))
            if (blend != null) map["BM"] = PdfName(blend)
            val ref = addObject(PdfDict(map))
            val states = ensureCategory(res, "ExtGState")
            val name = uniqueName()
            states[name] = ref
            return name
        }

        private fun registerImage(res: PdfDict, jpeg: ByteArray, w: Int, h: Int): String {
            val dict = LinkedHashMap<String, PdfObj>()
            dict["Type"] = PdfName("XObject")
            dict["Subtype"] = PdfName("Image")
            dict["Width"] = PdfNumber(w.toDouble())
            dict["Height"] = PdfNumber(h.toDouble())
            dict["ColorSpace"] = PdfName("DeviceRGB")
            dict["BitsPerComponent"] = PdfNumber(8.0)
            dict["Filter"] = PdfName("DCTDecode")
            dict["Length"] = PdfNumber(jpeg.size.toDouble())
            val ref = addObject(PdfStream(PdfDict(dict), jpeg))
            val xobjects = ensureCategory(res, "XObject")
            val name = uniqueName()
            xobjects[name] = ref
            return name
        }

        private fun appendContent(pageDict: PdfDict, data: ByteArray) {
            val stream = PdfStream(PdfDict(), data)
            val ref = addObject(stream)
            val existing = pageDict["Contents"]
            val list = ArrayList<PdfObj>()
            when (existing) {
                null, is PdfNull -> list.add(ref)
                is PdfRef -> {
                    val target = resolveLocal(existing)
                    if (target is PdfArray) list.addAll(target.items) else list.add(existing)
                    list.add(ref)
                }
                is PdfArray -> { list.addAll(existing.items); list.add(ref) }
                else -> { list.add(existing); list.add(ref) }
            }
            pageDict["Contents"] = PdfArray(list)
        }

        private fun appendAnnots(pageDict: PdfDict, refs: List<PdfRef>) {
            val existing = pageDict["Annots"]
            val list = ArrayList<PdfObj>()
            when (existing) {
                null, is PdfNull -> list.addAll(refs)
                is PdfRef -> {
                    val target = resolveLocal(existing)
                    if (target is PdfArray) {
                        target.items.addAll(refs)
                        return
                    }
                    list.add(existing); list.addAll(refs)
                }
                is PdfArray -> { list.addAll(existing.items); list.addAll(refs) }
                else -> { list.add(existing); list.addAll(refs) }
            }
            pageDict["Annots"] = PdfArray(list)
        }

        private fun appendOverlay(overlay: PdfOverlay, page: PdfPageEntry, pageDict: PdfDict,
                                  out: ByteArrayOutputStream) {
            fun ascii(s: String) { out.write(s.toByteArray(Charsets.ISO_8859_1)) }
            val res = resources(pageDict)
            val (dispW, dispH) = displaySize(page)
            when (overlay) {
                is TextOverlay -> {
                    val font = registerFont(res, overlay.bold)
                    val gs = if (overlay.opacity < .999f) registerGState(res, overlay.opacity) else null
                    val lines = overlay.text.replace("\r", "").split('\n').take(120)
                    val size = overlay.fontSize
                    val lineH = size * 1.22f
                    val blockH = lineH * lines.size
                    val widths = lines.map { approxWidth(it, size) }
                    val blockW = widths.maxOrNull() ?: 0f
                    val startX = if (overlay.centered) overlay.x * dispW - blockW / 2f else overlay.x * dispW
                    val startY = if (overlay.centered) overlay.y * dispH - blockH / 2f else overlay.y * dispH
                    val rad = Math.toRadians((page.rotation + overlay.rotation).toDouble())
                    val c = cos(rad).toFloat(); val s = sin(rad).toFloat()
                    val (r, g, b) = PdfBytes.colorComponents(overlay.color)
                    ascii("q\n")
                    if (gs != null) ascii("/$gs gs\n")
                    ascii("${PdfBytes.number(r)} ${PdfBytes.number(g)} ${PdfBytes.number(b)} rg\n")
                    for ((i, line) in lines.withIndex()) {
                        if (line.isEmpty()) continue
                        val lineX = if (overlay.centered) startX + (blockW - widths[i]) / 2f else startX
                        val baseline = startY + lineH * (i + .82f)
                        val (px, py) = displayToPdf(page, lineX, baseline)
                        val encoded = PdfBytes.winAnsi(line)
                        ascii("BT /$font ${PdfBytes.number(size)} Tf " +
                            "${PdfBytes.number(c)} ${PdfBytes.number(s)} ${PdfBytes.number(-s)} " +
                            "${PdfBytes.number(c)} ${PdfBytes.number(px)} ${PdfBytes.number(py)} Tm " +
                            "<${PdfBytes.hex(encoded)}> Tj ET\n")
                    }
                    ascii("Q\n")
                }
                is ImageOverlay -> {
                    val name = registerImage(res, overlay.jpeg, overlay.pixelWidth, overlay.pixelHeight)
                    val gs = if (overlay.opacity < .999f) registerGState(res, overlay.opacity) else null
                    val left = overlay.left * dispW; val top = overlay.top * dispH
                    val w = overlay.width * dispW; val h = overlay.height * dispH
                    val bl = displayToPdf(page, left, top + h)
                    val br = displayToPdf(page, left + w, top + h)
                    val tl = displayToPdf(page, left, top)
                    val vxX = br.first - bl.first; val vxY = br.second - bl.second
                    val vyX = tl.first - bl.first; val vyY = tl.second - bl.second
                    ascii("q\n")
                    if (gs != null) ascii("/$gs gs\n")
                    ascii("${PdfBytes.number(vxX)} ${PdfBytes.number(vxY)} ${PdfBytes.number(vyX)} " +
                        "${PdfBytes.number(vyY)} ${PdfBytes.number(bl.first)} ${PdfBytes.number(bl.second)} cm\n")
                    ascii("/$name Do\nQ\n")
                }
                is SignatureOverlay -> {
                    val gs = if (overlay.opacity < .999f) registerGState(res, overlay.opacity) else null
                    val (r, g, b) = PdfBytes.colorComponents(overlay.color)
                    ascii("q\n")
                    if (gs != null) ascii("/$gs gs\n")
                    ascii("${PdfBytes.number(r)} ${PdfBytes.number(g)} ${PdfBytes.number(b)} RG " +
                        "${PdfBytes.number(overlay.strokeWidth)} w 1 J 1 j\n")
                    for (stroke in overlay.strokes) {
                        if (stroke.isEmpty()) continue
                        val pts = stroke.map { p ->
                            displayToPdf(page, p.x * dispW, p.y * dispH)
                        }
                        if (pts.size == 1) {
                            val p = pts[0]
                            ascii("${PdfBytes.number(p.first)} ${PdfBytes.number(p.second)} m " +
                                "${PdfBytes.number(p.first + .4f)} ${PdfBytes.number(p.second)} l S\n")
                            continue
                        }
                        val first = pts[0]
                        ascii("${PdfBytes.number(first.first)} ${PdfBytes.number(first.second)} m\n")
                        for (i in 1 until pts.size) {
                            ascii("${PdfBytes.number(pts[i].first)} ${PdfBytes.number(pts[i].second)} l\n")
                        }
                        ascii("S\n")
                    }
                    ascii("Q\n")
                }
            }
        }

        private fun approxWidth(text: String, size: Float): Float {
            var units = 0f
            for (ch in text) {
                units += when (ch) {
                    'i', 'l', 'I', '!', '.', ',', '\'', ':', ';', '|', ' ' -> .28f
                    'm', 'w', 'M', 'W', '@' -> .85f
                    in 'A'..'Z' -> .68f
                    in '0'..'9' -> .56f
                    else -> .52f
                }
            }
            return units * size
        }

        private fun bbox(page: PdfPageEntry, left: Float, top: Float, right: Float, bottom: Float): FloatArray {
            val (dispW, dispH) = displaySize(page)
            val pts = listOf(
                displayToPdf(page, left * dispW, top * dispH),
                displayToPdf(page, right * dispW, top * dispH),
                displayToPdf(page, left * dispW, bottom * dispH),
                displayToPdf(page, right * dispW, bottom * dispH)
            )
            val x0 = pts.minOf { it.first }; val x1 = pts.maxOf { it.first }
            val y0 = pts.minOf { it.second }; val y1 = pts.maxOf { it.second }
            return floatArrayOf(x0, y0, x1, y1)
        }

        private fun rectArray(b: FloatArray): PdfArray = PdfArray(mutableListOf(
            PdfNumber(b[0].toDouble()), PdfNumber(b[1].toDouble()),
            PdfNumber(b[2].toDouble()), PdfNumber(b[3].toDouble())))

        private fun colorArray(color: Int): PdfArray {
            val (r, g, b) = PdfBytes.colorComponents(color)
            return PdfArray(mutableListOf(PdfNumber(r.toDouble()), PdfNumber(g.toDouble()), PdfNumber(b.toDouble())))
        }

        private fun addAnnotation(annot: PdfAnnotation, page: PdfPageEntry, pageDict: PdfDict,
                                  pageRef: PdfRef): PdfRef {
            val date = "D:" + SimpleDateFormat("yyyyMMddHHmmss", Locale.US).apply {
                timeZone = TimeZone.getTimeZone("UTC")
            }.format(Date())
            val map = LinkedHashMap<String, PdfObj>()
            map["Type"] = PdfName("Annot")
            map["P"] = pageRef
            map["M"] = pdfText(date)
            map["F"] = PdfNumber(4.0)
            when (annot) {
                is StickyNoteAnnotation -> {
                    val (dispW, dispH) = displaySize(page)
                    val (px, py) = displayToPdf(page, annot.x * dispW, annot.y * dispH)
                    map["Subtype"] = PdfName("Text")
                    map["Name"] = PdfName("Note")
                    map["Rect"] = rectArray(floatArrayOf(px - 11f, py - 11f, px + 11f, py + 11f))
                    map["Contents"] = pdfText(annot.text)
                    if (annot.author.isNotBlank()) map["T"] = pdfText(annot.author)
                    map["C"] = colorArray(annot.color)
                    map["Open"] = PdfBool(false)
                }
                is HighlightAnnotation -> {
                    val b = bbox(page, annot.left, annot.top, annot.right, annot.bottom)
                    val w = max(1f, b[2] - b[0]); val h = max(1f, b[3] - b[1])
                    val apBytes = ByteArrayOutputStream()
                    val (r, g, bl) = PdfBytes.colorComponents(annot.color)
                    apBytes.write(("q /GS gs ${PdfBytes.number(r)} ${PdfBytes.number(g)} ${PdfBytes.number(bl)} rg " +
                        "0 0 ${PdfBytes.number(w)} ${PdfBytes.number(h)} re f Q").toByteArray(Charsets.ISO_8859_1))
                    val apDict = PdfDict(linkedMapOf(
                        "Type" to PdfName("XObject"), "Subtype" to PdfName("Form"),
                        "BBox" to rectArray(floatArrayOf(0f, 0f, w, h)),
                        "Resources" to PdfDict(linkedMapOf(
                            "ExtGState" to PdfDict(linkedMapOf("GS" to PdfDict(linkedMapOf(
                                "Type" to PdfName("ExtGState"), "ca" to PdfNumber(.35),
                                "CA" to PdfNumber(.35), "BM" to PdfName("Multiply")))))
                        ))
                    ))
                    val apRef = addObject(PdfStream(apDict, apBytes.toByteArray()))
                    map["Subtype"] = PdfName("Highlight")
                    map["Rect"] = rectArray(b)
                    map["QuadPoints"] = PdfArray(mutableListOf(
                        PdfNumber(b[0].toDouble()), PdfNumber(b[3].toDouble()),
                        PdfNumber(b[2].toDouble()), PdfNumber(b[3].toDouble()),
                        PdfNumber(b[0].toDouble()), PdfNumber(b[1].toDouble()),
                        PdfNumber(b[2].toDouble()), PdfNumber(b[1].toDouble())))
                    map["C"] = colorArray(annot.color)
                    map["CA"] = PdfNumber(.35)
                    map["Contents"] = pdfText(annot.contents)
                    map["AP"] = PdfDict(linkedMapOf("N" to apRef))
                }
                is FreeTextAnnotation -> {
                    val b = bbox(page, annot.left, annot.top, annot.right, annot.bottom)
                    val w = max(1f, b[2] - b[0]); val h = max(1f, b[3] - b[1])
                    val fontRef = fontRefs.getOrPut(false) {
                        addObject(PdfDict(linkedMapOf(
                            "Type" to PdfName("Font"), "Subtype" to PdfName("Type1"),
                            "BaseFont" to PdfName("Helvetica"), "Encoding" to PdfName("WinAnsiEncoding"))))
                    }
                    val lines = annot.text.replace("\r", "").split('\n').take(60)
                    val fontSize = min(annot.fontSize, max(4f, h / (lines.size * 1.24f + .6f)))
                    val (r, g, bl) = PdfBytes.colorComponents(annot.color)
                    val ap = ByteArrayOutputStream()
                    ap.write(("q ${PdfBytes.number(r)} ${PdfBytes.number(g)} ${PdfBytes.number(bl)} rg " +
                        "/Helv ${PdfBytes.number(fontSize)} Tf\n").toByteArray(Charsets.ISO_8859_1))
                    for ((i, line) in lines.withIndex()) {
                        if (line.isEmpty()) continue
                        val y = h - fontSize * (i + 1.15f)
                        if (y < -fontSize) break
                        ap.write(("1 0 0 1 2 ${PdfBytes.number(y)} Tm " +
                            "<${PdfBytes.hex(PdfBytes.winAnsi(line))}> Tj\n").toByteArray(Charsets.ISO_8859_1))
                    }
                    ap.write("Q".toByteArray(Charsets.ISO_8859_1))
                    val apDict = PdfDict(linkedMapOf(
                        "Type" to PdfName("XObject"), "Subtype" to PdfName("Form"),
                        "BBox" to rectArray(floatArrayOf(0f, 0f, w, h)),
                        "Resources" to PdfDict(linkedMapOf(
                            "Font" to PdfDict(linkedMapOf("Helv" to fontRef))))
                    ))
                    val apRef = addObject(PdfStream(apDict, ap.toByteArray()))
                    map["Subtype"] = PdfName("FreeText")
                    map["Rect"] = rectArray(b)
                    map["Contents"] = pdfText(annot.text)
                    map["DA"] = pdfText("${PdfBytes.number(r)} ${PdfBytes.number(g)} ${PdfBytes.number(bl)} rg " +
                        "/Helv ${PdfBytes.number(fontSize)} Tf")
                    map["DR"] = PdfDict(linkedMapOf("Font" to PdfDict(linkedMapOf("Helv" to fontRef))))
                    map["Q"] = PdfNumber(0.0)
                    map["C"] = colorArray(annot.color)
                    map["Border"] = PdfArray(mutableListOf(
                        PdfNumber(0.0), PdfNumber(0.0), PdfNumber(0.0)))
                    map["BS"] = PdfDict(linkedMapOf("W" to PdfNumber(0.0)))
                    map["AP"] = PdfDict(linkedMapOf("N" to apRef))
                }
                is InkAnnotation -> {
                    val (dispW, dispH) = displaySize(page)
                    val pdfStrokes = annot.strokes.map { stroke ->
                        stroke.map { p -> displayToPdf(page, p.x * dispW, p.y * dispH) }
                    }
                    val allPts = pdfStrokes.flatten()
                    val x0 = allPts.minOf { it.first } - 2f; val x1 = allPts.maxOf { it.first } + 2f
                    val y0 = allPts.minOf { it.second } - 2f; val y1 = allPts.maxOf { it.second } + 2f
                    val b = floatArrayOf(x0, y0, max(x1, x0 + 2f), max(y1, y0 + 2f))
                    val w = max(2f, b[2] - b[0]); val h = max(2f, b[3] - b[1])
                    val (r, g, bl) = PdfBytes.colorComponents(annot.color)
                    val ap = ByteArrayOutputStream()
                    ap.write(("q ${PdfBytes.number(r)} ${PdfBytes.number(g)} ${PdfBytes.number(bl)} RG " +
                        "${PdfBytes.number(annot.width)} w 1 J 1 j\n").toByteArray(Charsets.ISO_8859_1))
                    for (stroke in pdfStrokes) {
                        if (stroke.isEmpty()) continue
                        if (stroke.size == 1) {
                            val p = stroke[0]
                            ap.write(("${PdfBytes.number(p.first - b[0])} ${PdfBytes.number(p.second - b[1])} m " +
                                "${PdfBytes.number(p.first - b[0] + .4f)} ${PdfBytes.number(p.second - b[1])} l S\n")
                                .toByteArray(Charsets.ISO_8859_1))
                            continue
                        }
                        val first = stroke[0]
                        ap.write(("${PdfBytes.number(first.first - b[0])} ${PdfBytes.number(first.second - b[1])} m\n")
                            .toByteArray(Charsets.ISO_8859_1))
                        for (i in 1 until stroke.size) {
                            ap.write(("${PdfBytes.number(stroke[i].first - b[0])} " +
                                "${PdfBytes.number(stroke[i].second - b[1])} l\n").toByteArray(Charsets.ISO_8859_1))
                        }
                        ap.write("S\n".toByteArray(Charsets.ISO_8859_1))
                    }
                    ap.write("Q".toByteArray(Charsets.ISO_8859_1))
                    val apDict = PdfDict(linkedMapOf(
                        "Type" to PdfName("XObject"), "Subtype" to PdfName("Form"),
                        "BBox" to rectArray(floatArrayOf(0f, 0f, w, h))
                    ))
                    val apRef = addObject(PdfStream(apDict, ap.toByteArray()))
                    val inkList = PdfArray(corpusStrokes(pdfStrokes))
                    map["Subtype"] = PdfName("Ink")
                    map["Rect"] = rectArray(b)
                    map["InkList"] = inkList
                    map["C"] = colorArray(annot.color)
                    map["Border"] = PdfArray(mutableListOf(
                        PdfNumber(0.0), PdfNumber(0.0), PdfNumber(annot.width.toDouble())))
                    map["Contents"] = pdfText(annot.contents)
                    map["AP"] = PdfDict(linkedMapOf("N" to apRef))
                }
            }
            return addObject(PdfDict(map))
        }

        private fun corpusStrokes(strokes: List<List<Pair<Float, Float>>>): MutableList<PdfObj> {
            val list = ArrayList<PdfObj>(strokes.size)
            for (s in strokes) {
                val arr = ArrayList<PdfObj>(s.size * 2)
                for ((x, y) in s) { arr.add(PdfNumber(x.toDouble())); arr.add(PdfNumber(y.toDouble())) }
                list.add(PdfArray(arr))
            }
            return list
        }
    }
}
