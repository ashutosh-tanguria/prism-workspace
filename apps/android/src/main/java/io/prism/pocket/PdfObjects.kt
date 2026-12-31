package io.prism.pocket

import java.io.ByteArrayOutputStream
import java.util.zip.Deflater
import java.util.zip.Inflater
import kotlin.math.ceil

internal sealed class PdfObj
internal class PdfName(val name: String) : PdfObj()
internal class PdfString(val bytes: ByteArray) : PdfObj()
internal data class PdfNumber(val value: Double) : PdfObj() {
    val int: Int get() = value.toInt()
}
internal data class PdfBool(val value: Boolean) : PdfObj()
internal object PdfNull : PdfObj()
internal data class PdfRef(val num: Int, val gen: Int = 0) : PdfObj()
internal class PdfArray(val items: MutableList<PdfObj> = ArrayList()) : PdfObj()
internal class PdfDict(val map: MutableMap<String, PdfObj> = LinkedHashMap()) : PdfObj() {
    operator fun get(key: String): PdfObj? = map[key]
    operator fun set(key: String, value: PdfObj) { map[key] = value }
    fun name(key: String): String? = (map[key] as? PdfName)?.name
    fun copy(): PdfDict = PdfDict(LinkedHashMap(map))
}
internal class PdfStream(val dict: PdfDict, val raw: ByteArray) : PdfObj()

internal data class PdfPageInfo(val index: Int, val width: Float, val height: Float, val rotation: Int)
internal data class PdfDocumentInfo(
    val pageCount: Int,
    val pages: List<PdfPageInfo>,
    val metadata: PdfMetadata,
    val encrypted: Boolean
)

internal class PdfParseException(message: String) : Exception(message)

/** Low-level PDF token reader for object graphs (content streams stay opaque). */
internal class PdfParser(val data: ByteArray, var pos: Int = 0) {
    val end: Int get() = data.size

    companion object {
        fun isWs(b: Int): Boolean = b == 0 || b == 9 || b == 10 || b == 12 || b == 13 || b == 32
        fun isDelim(b: Int): Boolean = b == 40 || b == 41 || b == 60 || b == 62 || b == 91 ||
            b == 93 || b == 123 || b == 125 || b == 47 || b == 37
        fun isBoundary(b: Int): Boolean = isWs(b) || isDelim(b)
    }

    fun skipWs() {
        while (pos < end) {
            val b = data[pos].toInt() and 255
            if (isWs(b)) pos++
            else if (b == 37) { // % comment
                pos++
                while (pos < end && data[pos].toInt() != 10 && data[pos].toInt() != 13) pos++
            } else break
        }
    }

    fun peekByte(): Int = if (pos < end) data[pos].toInt() and 255 else -1

    fun startsWith(s: String): Boolean {
        if (pos + s.length > end) return false
        for (i in s.indices) if ((data[pos + i].toInt() and 255) != s[i].code) return false
        return true
    }

    fun consumeKeyword(keyword: String): Boolean {
        skipWs()
        if (!startsWith(keyword)) return false
        val after = pos + keyword.length
        if (after < end && !isBoundary(data[after].toInt() and 255)) return false
        pos = after
        return true
    }

    fun requireKeyword(keyword: String) {
        if (!consumeKeyword(keyword)) throw PdfParseException("Expected $keyword")
    }

    fun readToken(): String {
        skipWs()
        val start = pos
        while (pos < end) {
            val b = data[pos].toInt() and 255
            if (isWs(b) || isDelim(b)) break
            pos++
        }
        if (pos == start) throw PdfParseException("Expected token")
        return String(data, start, pos - start, Charsets.ISO_8859_1)
    }

    fun readIntToken(): Int {
        val tok = readToken()
        return tok.toIntOrNull() ?: throw PdfParseException("Expected integer")
    }

    fun parseObject(): PdfObj {
        skipWs()
        val b = peekByte()
        if (b < 0) throw PdfParseException("Unexpected end of PDF")
        return when {
            b == 47 -> parseName()
            b == 40 -> parseLiteralString()
            b == 60 -> {
                if (pos + 1 < end && (data[pos + 1].toInt() and 255) == 60) parseDict()
                else parseHexString()
            }
            b == 91 -> parseArray()
            b in 48..57 || b == 43 || b == 45 || b == 46 -> parseNumberOrRef()
            b == 116 -> { if (consumeKeyword("true")) PdfBool(true) else throw PdfParseException("Bad token") }
            b == 102 -> { if (consumeKeyword("false")) PdfBool(false) else throw PdfParseException("Bad token") }
            b == 110 -> { if (consumeKeyword("null")) PdfNull else throw PdfParseException("Bad token") }
            else -> throw PdfParseException("Unexpected byte $b")
        }
    }

    private fun parseName(): PdfName {
        skipWs()
        if (peekByte() != 47) throw PdfParseException("Expected name")
        pos++
        val out = ByteArrayOutputStream()
        while (pos < end) {
            val b = data[pos].toInt() and 255
            if (isWs(b) || isDelim(b)) break
            if (b == 35 && pos + 2 < end) {
                val hi = Character.digit(data[pos + 1].toInt().toChar(), 16)
                val lo = Character.digit(data[pos + 2].toInt().toChar(), 16)
                if (hi >= 0 && lo >= 0) { out.write((hi shl 4) or lo); pos += 3; continue }
            }
            out.write(b)
            pos++
        }
        return PdfName(String(out.toByteArray(), Charsets.ISO_8859_1))
    }

    private fun parseLiteralString(): PdfString {
        pos++ // (
        val out = ByteArrayOutputStream()
        var depth = 1
        while (pos < end && depth > 0) {
            val b = data[pos++].toInt() and 255
            when (b) {
                40 -> { depth++; out.write(b) }
                41 -> { depth--; if (depth > 0) out.write(b) }
                92 -> { // backslash
                    if (pos >= end) break
                    val c = data[pos++].toInt() and 255
                    when (c) {
                        110 -> out.write(10)
                        114 -> out.write(13)
                        116 -> out.write(9)
                        98 -> out.write(8)
                        102 -> out.write(12)
                        40 -> out.write(40)
                        41 -> out.write(41)
                        92 -> out.write(92)
                        13 -> if (pos < end && data[pos].toInt() == 10) pos++
                        10 -> Unit
                        in 48..55 -> {
                            var v = c - 48
                            var k = 1
                            while (k < 3 && pos < end) {
                                val d = data[pos].toInt() and 255
                                if (d !in 48..55) break
                                v = v * 8 + (d - 48)
                                pos++
                                k++
                            }
                            out.write(v and 255)
                        }
                        else -> out.write(c)
                    }
                }
                else -> out.write(b)
            }
        }
        return PdfString(out.toByteArray())
    }

    private fun parseHexString(): PdfString {
        pos++ // <
        val out = ByteArrayOutputStream()
        var high = -1
        while (pos < end) {
            val c = data[pos++].toInt() and 255
            if (c == 62) break
            if (isWs(c)) continue
            val d = Character.digit(c.toChar(), 16)
            if (d < 0) throw PdfParseException("Invalid hex string")
            if (high < 0) high = d else { out.write((high shl 4) or d); high = -1 }
        }
        if (high >= 0) out.write(high shl 4)
        return PdfString(out.toByteArray())
    }

    private fun parseArray(): PdfArray {
        pos++ // [
        val items = ArrayList<PdfObj>()
        while (true) {
            skipWs()
            if (peekByte() == 93) { pos++; break }
            if (peekByte() < 0) throw PdfParseException("Unterminated array")
            items.add(parseObject())
        }
        return PdfArray(items)
    }

    private fun parseDict(): PdfDict {
        pos += 2 // <<
        val map = LinkedHashMap<String, PdfObj>()
        while (true) {
            skipWs()
            if (startsWith(">>")) { pos += 2; break }
            if (peekByte() != 47) throw PdfParseException("Expected dictionary key")
            val key = parseName().name
            map[key] = parseObject()
        }
        return PdfDict(map)
    }

    private fun parseNumberOrRef(): PdfObj {
        skipWs()
        val start = pos
        var negative = false
        var plus = false
        while (pos < end) {
            val b = data[pos].toInt() and 255
            if (isWs(b) || isDelim(b)) break
            if (data[pos].toInt().toChar() == '-' && pos == start) negative = true
            if (data[pos].toInt().toChar() == '+' && pos == start) plus = true
            pos++
        }
        if (pos == start) throw PdfParseException("Expected number")
        val token = String(data, start, pos - start, Charsets.ISO_8859_1)
        val d = token.toDoubleOrNull() ?: throw PdfParseException("Bad number $token")
        val intOnly = token.all { it.isDigit() } && token.isNotEmpty() && token.length <= 9
        if (intOnly && !negative && !plus) {
            val first = token.toInt()
            val save = pos
            skipWs()
            if (peekByte() in 48..57) {
                val gStart = pos
                while (pos < end) {
                    val b = data[pos].toInt() and 255
                    if (b in 48..57) pos++ else break
                }
                val genText = String(data, gStart, pos - gStart, Charsets.ISO_8859_1)
                skipWs()
                val isR = peekByte() == 82
                if (isR && genText.length <= 5) {
                    val after = pos + 1
                    if (after >= end || isBoundary(data[after].toInt() and 255)) {
                        pos++
                        return PdfRef(first, genText.toInt())
                    }
                }
            }
            pos = save
        }
        return PdfNumber(d)
    }
}

internal object PdfFilters {
    fun decodeStream(pool: PdfPool, stream: PdfStream): ByteArray =
        decode(stream.raw, pool.resolve(stream.dict["Filter"]), pool.resolve(stream.dict["DecodeParms"])) { pool.resolve(it) }

    fun decode(raw: ByteArray, rawFilter: PdfObj?, rawParms: PdfObj?,
               resolve: (PdfObj) -> PdfObj?): ByteArray {
        val filterObj = if (rawFilter is PdfRef) resolve(rawFilter) else rawFilter
        if (filterObj == null || filterObj is PdfNull) return raw
        val filterResolved = resolve(filterObj) ?: filterObj
        val filters = when (filterResolved) {
            is PdfName -> listOf(filterResolved.name)
            is PdfArray -> filterResolved.items.mapNotNull { (resolve(it) as? PdfName)?.name }
            else -> emptyList()
        }
        val parmsRaw = if (rawParms is PdfRef) (resolve(rawParms) ?: rawParms) else rawParms
        val parmsObj = if (parmsRaw is PdfRef) (resolve(parmsRaw) ?: parmsRaw) else parmsRaw
        val parms: List<PdfDict?> = when (parmsObj) {
            is PdfDict -> listOf(parmsObj)
            is PdfArray -> parmsObj.items.map { resolve(it) as? PdfDict }
            else -> emptyList()
        }
        var data = raw
        for ((i, f) in filters.withIndex()) {
            val p = parms.getOrNull(i)
            data = when (f) {
                "FlateDecode", "Fl" -> applyPredictor(inflate(data), p, resolve)
                "ASCIIHexDecode", "AHx" -> asciiHex(data)
                "ASCII85Decode", "A85" -> ascii85(data)
                "RunLengthDecode", "RL" -> runLength(data)
                "LZWDecode", "LZW" -> applyPredictor(lzw(data, (p?.get("EarlyChange") as? PdfNumber)?.int ?: 1), p, resolve)
                "Crypt" -> data
                else -> throw PdfParseException("Unsupported stream filter $f")
            }
        }
        return data
    }

    fun encodeFlate(data: ByteArray, level: Int = 9): ByteArray {
        val deflater = Deflater(level)
        try {
            deflater.setInput(data)
            deflater.finish()
            val out = ByteArrayOutputStream(maxOf(64, data.size / 2))
            val buf = ByteArray(16384)
            while (!deflater.finished()) {
                val n = deflater.deflate(buf)
                if (n > 0) out.write(buf, 0, n)
                if (n == 0 && deflater.needsInput()) break
            }
            return out.toByteArray()
        } finally {
            deflater.end()
        }
    }

    private fun inflate(data: ByteArray): ByteArray {
        fun attempt(nowrap: Boolean): ByteArray? {
            val inflater = Inflater(nowrap)
            try {
                inflater.setInput(data)
                val out = ByteArrayOutputStream(maxOf(64, data.size * 2))
                val buf = ByteArray(16384)
                var guard = 0
                while (!inflater.finished() && guard++ < 100000) {
                    val n = try { inflater.inflate(buf) } catch (_: Exception) { return null }
                    if (n == 0) {
                        if (inflater.needsInput() || inflater.needsDictionary()) break
                    } else out.write(buf, 0, n)
                }
                if (out.size() == 0 && data.isNotEmpty() && !nowrap && !inflater.finished()) return null
                return out.toByteArray()
            } finally {
                inflater.end()
            }
        }
        return attempt(false) ?: attempt(true) ?: throw PdfParseException("Invalid Flate stream")
    }

    private fun asciiHex(data: ByteArray): ByteArray {
        val out = ByteArrayOutputStream()
        var high = -1
        for (byte in data) {
            val c = byte.toInt() and 255
            if (c == 62) break
            if (PdfParser.isWs(c)) continue
            val d = Character.digit(c.toChar(), 16)
            if (d < 0) break
            if (high < 0) high = d else { out.write((high shl 4) or d); high = -1 }
        }
        if (high >= 0) out.write(high shl 4)
        return out.toByteArray()
    }

    private fun ascii85(data: ByteArray): ByteArray {
        val out = ByteArrayOutputStream()
        val group = IntArray(5)
        var count = 0
        var i = 0
        while (i < data.size) {
            val c = data[i].toInt() and 255
            if (c == 126) break // ~>
            if (PdfParser.isWs(c)) { i++; continue }
            if (c == 122 && count == 0) { // z
                out.write(byteArrayOf(0, 0, 0, 0)); i++; continue
            }
            if (c < 33 || c > 117) { i++; continue }
            group[count++] = c - 33
            if (count == 5) {
                var v = 0L
                for (k in 0..4) v = v * 85 + group[k]
                out.write((v shr 24).toInt() and 255)
                out.write((v shr 16).toInt() and 255)
                out.write((v shr 8).toInt() and 255)
                out.write(v.toInt() and 255)
                count = 0
            }
            i++
        }
        if (count > 1) {
            val original = count
            while (count < 5) group[count++] = 84
            var v = 0L
            for (k in 0..4) v = v * 85 + group[k]
            val bytes = byteArrayOf(
                (v shr 24).toInt().toByte(), (v shr 16).toInt().toByte(),
                (v shr 8).toInt().toByte(), v.toInt().toByte()
            )
            out.write(bytes, 0, original - 1)
        }
        return out.toByteArray()
    }

    private fun runLength(data: ByteArray): ByteArray {
        val out = ByteArrayOutputStream()
        var i = 0
        while (i < data.size) {
            val len = data[i++].toInt() and 255
            if (len == 128) break
            if (len < 128) {
                val n = minOf(len + 1, data.size - i)
                out.write(data, i, n)
                i += n
            } else if (i < data.size) {
                val b = data[i++]
                repeat(257 - len) { out.write(b.toInt()) }
            }
        }
        return out.toByteArray()
    }

    private fun lzw(data: ByteArray, earlyChange: Int): ByteArray {
        val dict = ArrayList<ByteArray>()
        for (i in 0..255) dict.add(byteArrayOf(i.toByte()))
        dict.add(ByteArray(0)); dict.add(ByteArray(0)) // 256 clear, 257 EOD
        var codeSize = 9
        var nextCode = 258
        val out = ByteArrayOutputStream()
        var bitPos = 0
        var prev: ByteArray? = null
        fun readCode(): Int {
            if (bitPos + codeSize > data.size * 8) return 257
            var code = 0
            for (bit in 0 until codeSize) {
                val p = bitPos + bit
                val bitVal = (data[p / 8].toInt() shr (7 - (p % 8))) and 1
                code = (code shl 1) or bitVal
            }
            bitPos += codeSize
            return code
        }
        var guard = 0
        while (guard++ < 10_000_000) {
            val code = readCode()
            if (code == 257) break
            if (code == 256) {
                dict.clear()
                for (i in 0..255) dict.add(byteArrayOf(i.toByte()))
                dict.add(ByteArray(0)); dict.add(ByteArray(0))
                codeSize = 9; nextCode = 258; prev = null
                continue
            }
            val entry: ByteArray = if (code < dict.size) dict[code] else {
                val p = prev ?: break
                p + p[0]
            }
            out.write(entry)
            if (prev != null && nextCode < 4096) {
                dict.add(prev + entry[0])
                nextCode++
                if (nextCode + earlyChange == (1 shl codeSize) && codeSize < 12) codeSize++
            }
            prev = entry
        }
        return out.toByteArray()
    }

    private fun applyPredictor(data: ByteArray, parms: PdfDict?, resolve: (PdfObj) -> PdfObj?): ByteArray {
        if (parms == null) return data
        fun num(key: String, default: Int): Int {
            val value = parms[key] ?: return default
            val resolved = resolve(value) ?: value
            return (resolved as? PdfNumber)?.int ?: default
        }
        val predictor = num("Predictor", 1)
        if (predictor <= 1) return data
        val columns = num("Columns", 1).coerceIn(1, 1_000_000)
        val colors = num("Colors", 1).coerceIn(1, 64)
        val bits = num("BitsPerComponent", 8).coerceIn(1, 16)
        val rowBytes = ((columns.toLong() * colors * bits + 7) / 8).toInt().coerceAtLeast(1)
        val bpp = maxOf(1, (colors * bits + 7) / 8)
        if (predictor == 2) {
            if (bits != 8) return data
            val rows = data.size / rowBytes
            val out = data.copyOf()
            for (r in 0 until rows) {
                val base = r * rowBytes
                for (i in colors until rowBytes) {
                    out[base + i] = (out[base + i].toInt() + out[base + i - colors].toInt()).toByte()
                }
            }
            return out
        }
        if (predictor < 10) return data
        val rows = data.size / (rowBytes + 1)
        val out = ByteArray(rows * rowBytes)
        var prev = ByteArray(rowBytes)
        var pos = 0
        for (r in 0 until rows) {
            val filter = data[pos++].toInt() and 255
            val row = ByteArray(rowBytes)
            for (i in 0 until rowBytes) {
                val rawByte = data[pos++].toInt() and 255
                val left = if (i >= bpp) row[i - bpp].toInt() and 255 else 0
                val up = prev[i].toInt() and 255
                val upLeft = if (i >= bpp) prev[i - bpp].toInt() and 255 else 0
                val value = when (filter) {
                    0 -> rawByte
                    1 -> rawByte + left
                    2 -> rawByte + up
                    3 -> rawByte + ((left + up) / 2)
                    4 -> {
                        val p = left + up - upLeft
                        val pa = kotlin.math.abs(p - left)
                        val pb = kotlin.math.abs(p - up)
                        val pc = kotlin.math.abs(p - upLeft)
                        rawByte + if (pa <= pb && pa <= pc) left else if (pb <= pc) up else upLeft
                    }
                    else -> rawByte
                }
                row[i] = (value and 255).toByte()
            }
            System.arraycopy(row, 0, out, r * rowBytes, rowBytes)
            prev = row
        }
        return out
    }
}
