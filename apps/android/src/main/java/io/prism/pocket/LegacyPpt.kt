package io.prism.pocket

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.text.Layout
import android.text.StaticLayout
import android.text.TextPaint
import java.io.ByteArrayOutputStream
import java.io.InputStream

// Bounded, read-only compatibility reader for legacy binary PowerPoint (.ppt).
// It reads the compound file and Presentation stream, extracts slide text atoms
// and renders them. It never runs macros, ActiveX, scripts or embedded objects.
private const val CFB_MAX = 64 shl 20
private const val PPT_MAX_SLIDES = 1000
private const val PPT_MAX_TEXT = 2 shl 20

private class CompoundFile(private val data: ByteArray) {
    private val major: Int
    private val sectorSize: Int
    private val miniSize: Int
    private val miniCutoff: Long
    private val fat: IntArray
    private val miniFat: IntArray
    private val miniStream: ByteArray
    private val entries: List<Entry>

    class Entry(val name: String, val type: Int, val start: Int, val size: Long)

    init {
        require(data.size >= 512 && data[0] == 0xD0.toByte() && data[1] == 0xCF.toByte() &&
            data[2] == 0x11.toByte() && data[3] == 0xE0.toByte() &&
            data[4] == 0xA1.toByte() && data[5] == 0xB1.toByte() &&
            data[6] == 0x1A.toByte() && data[7] == 0xE1.toByte()) { "Not a legacy presentation" }
        require(u16(28) == 0xFFFE) { "Unsupported byte order" }
        major = u16(26).also { require(it == 3 || it == 4) }
        sectorSize = 1 shl u16(30).also { require(it == 9 || it == 12) }
        miniSize = 1 shl u16(32).also { require(it == 6) }
        miniCutoff = u32(56)
        val fatCount = u32(44).toInt().also { require(it in 1..65536) }
        val firstDir = u32(48).toInt()
        val firstMiniFat = u32(60).toInt()
        val miniFatCount = u32(64).toInt().also { require(it in 0..65536) }
        val firstDifat = u32(68).toInt()
        val difatCount = u32(72).toInt().also { require(it in 0..65536) }
        val fatSectors = ArrayList<Int>()
        for (i in 0 until 109) {
            val s = u32(76 + i * 4).toInt()
            if (s >= 0) fatSectors.add(s)
        }
        var difat = firstDifat
        val seenDifat = HashSet<Int>()
        var walked = 0
        while (difat >= 0 && walked++ < difatCount) {
            require(seenDifat.add(difat))
            val sector = readSector(difat)
            val slots = sectorSize / 4
            for (i in 0 until slots - 1) {
                val s = le32(sector, i * 4)
                if (s >= 0) fatSectors.add(s)
            }
            difat = le32(sector, (slots - 1) * 4)
        }
        require(fatSectors.size >= fatCount) { "Truncated allocation table" }
        val fatEntries = ArrayList<Int>()
        for (i in 0 until fatCount) {
            val sector = readSector(fatSectors[i])
            for (j in 0 until sectorSize / 4) fatEntries.add(le32(sector, j * 4))
        }
        fat = fatEntries.toIntArray()
        val miniFatEntries = ArrayList<Int>()
        var mini = firstMiniFat
        val seenMini = HashSet<Int>()
        var miniBaseCount = 0
        while (mini >= 0 && miniBaseCount++ < miniFatCount) {
            require(seenMini.add(mini))
            val sector = readSector(mini)
            for (j in 0 until sectorSize / 4) miniFatEntries.add(le32(sector, j * 4))
            mini = fat.getOrNull(mini)?.takeIf { it >= 0 } ?: -1
        }
        miniFat = miniFatEntries.toIntArray()
        val dir = chain(firstDir, fat, sectorSize).toByteArray()
        val list = ArrayList<Entry>()
        var rootEntry: Entry? = null
        for (off in 0 until dir.size - 127 step 128) {
            val type = dir[off + 66].toInt() and 255
            if (type !in listOf(1, 2, 5)) continue
            val nameLen = le16(dir, off + 64)
            require(nameLen in 2..64 && nameLen % 2 == 0)
            val name = String(dir, off, nameLen - 2, Charsets.UTF_16LE)
            val start = le32(dir, off + 116)
            val size = if (major == 3) le32(dir, off + 120).toLong() and 0xFFFFFFFFL else le64(dir, off + 120)
            val entry = Entry(name, type, start, size)
            require(entry.size in 0..CFB_MAX.toLong())
            list.add(entry)
            if (type == 5) rootEntry = entry
        }
        require(list.isNotEmpty()) { "Missing directory" }
        entries = list
        val root = rootEntry ?: entries.first()
        miniStream = if (root.size > 0) readChain(root.start, fat, root.size.toInt()) else ByteArray(0)
    }

    private fun le16(b: ByteArray, o: Int) = (b[o].toInt() and 255) or
        ((b[o + 1].toInt() and 255) shl 8)

    private fun le32(b: ByteArray, o: Int): Int = le16(b, o) or (le16(b, o + 2) shl 16)

    private fun le64(b: ByteArray, o: Int): Long {
        val lo = le32(b, o).toLong() and 0xFFFFFFFFL
        val hi = le32(b, o + 4).toLong() and 0xFFFFFFFFL
        require(hi <= 0x7FFFFFFFL)
        return lo or (hi shl 32)
    }

    private fun u16(o: Int) = le16(data, o)

    private fun u32(o: Int): Long = le32(data, o).toLong() and 0xFFFFFFFFL

    private fun readSector(id: Int): ByteArray {
        require(id >= 0)
        val start = (id + 1).toLong() * sectorSize
        require(start in 0 until data.size.toLong()) { "Invalid sector" }
        val offset = start.toInt()
        val end = minOf(data.size, offset + sectorSize)
        val out = ByteArray(sectorSize)
        data.copyInto(out, 0, offset, end)
        return out
    }

    private fun chain(start: Int, table: IntArray, limit: Int): List<ByteArray> {
        val out = ArrayList<ByteArray>()
        val seen = HashSet<Int>()
        var id = start
        while (id >= 0) {
            require(seen.add(id) && out.size < 131072) { "Allocation cycle" }
            out.add(readSector(id))
            id = table.getOrNull(id) ?: -1
        }
        require(out.size.toLong() * sectorSize >= limit) { "Short stream" }
        return out
    }

    private fun List<ByteArray>.toByteArray(): ByteArray {
        val out = ByteArrayOutputStream()
        for (s in this) out.write(s)
        return out.toByteArray()
    }

    private fun readChain(start: Int, table: IntArray, size: Int): ByteArray {
        require(size in 0..CFB_MAX)
        val parts = chain(start, table, size)
        val out = ByteArray(size)
        var pos = 0
        for (s in parts) {
            if (pos >= size) break
            val n = minOf(s.size, size - pos)
            s.copyInto(out, pos, 0, n)
            pos += n
        }
        require(pos == size) { "Truncated stream" }
        return out
    }

    fun stream(name: String): ByteArray {
        val entry = entries.firstOrNull { it.type == 2 && it.name.equals(name, ignoreCase = true) }
            ?: error("Missing presentation stream")
        require(entry.size in 1..CFB_MAX.toLong())
        val size = entry.size.toInt()
        if (entry.size < miniCutoff) {
            val out = ByteArray(size)
            val seen = HashSet<Int>()
            var id = entry.start
            var pos = 0
            while (pos < size && id >= 0) {
                require(seen.add(id) && seen.size < 131072) { "Mini allocation cycle" }
                val start = id * miniSize
                require(start >= 0 && start < miniStream.size) { "Invalid mini sector" }
                val n = minOf(miniSize, size - pos, miniStream.size - start)
                miniStream.copyInto(out, pos, start, start + n)
                pos += n
                id = miniFat.getOrNull(id) ?: -1
            }
            require(pos == size) { "Truncated mini stream" }
            return out
        }
        return readChain(entry.start, fat, size)
    }
}

private fun readBounded(input: InputStream): ByteArray {
    val out = ByteArrayOutputStream()
    input.use { src ->
        val buf = ByteArray(65536)
        var total = 0
        while (true) {
            val n = src.read(buf)
            if (n < 0) break
            total += n
            require(total <= CFB_MAX) { "Legacy presentation is too large" }
            out.write(buf, 0, n)
        }
    }
    return out.toByteArray()
}

private fun pptText(bytes: ByteArray): List<String> {
    val slides = ArrayList<StringBuilder>()
    var total = 0
    fun addText(text: String) {
        if (slides.isEmpty()) slides.add(StringBuilder())
        val clean = text.replace('\r', '\n').replace('\u000B', '\n')
            .filter { it == '\n' || it == '\t' || it.code >= 32 }.take(16384)
        if (clean.isBlank()) return
        total += clean.length
        require(total <= PPT_MAX_TEXT) { "Legacy presentation text is too large" }
        val current = slides.last()
        if (current.isNotEmpty()) current.append('\n')
        current.append(clean.trim())
    }
    fun walk(start: Int, end: Int, depth: Int, insideSlide: Boolean) {
        require(depth <= 24)
        var o = start
        while (o + 8 <= end) {
            val verInst = (bytes[o].toInt() and 255) or ((bytes[o + 1].toInt() and 255) shl 8)
            val type = (bytes[o + 2].toInt() and 255) or ((bytes[o + 3].toInt() and 255) shl 8)
            val len = ((bytes[o + 4].toInt() and 255).toLong()) or
                ((bytes[o + 5].toInt() and 255).toLong() shl 8) or
                ((bytes[o + 6].toInt() and 255).toLong() shl 16) or
                ((bytes[o + 7].toInt() and 255).toLong() shl 24)
            require(len >= 0 && o.toLong() + 8 + len <= end) { "Invalid presentation record" }
            val body = o + 8
            val next = body + len.toInt()
            val version = verInst and 0xF
            if (version == 0xF) {
                if (type == 1006 && !insideSlide) {
                    require(slides.size < PPT_MAX_SLIDES) { "Too many slides" }
                    slides.add(StringBuilder())
                    walk(body, next, depth + 1, true)
                } else if (type != 1006 || insideSlide) {
                    walk(body, next, depth + 1, insideSlide)
                }
            } else if (insideSlide) {
                when (type) {
                    4000 -> addText(String(bytes, body, len.toInt(), Charsets.UTF_16LE))
                    4001 -> addText(String(bytes, body, len.toInt(), Charsets.ISO_8859_1))
                    4026 -> addText(String(bytes, body, len.toInt(), Charsets.UTF_16LE))
                }
            }
            o = next
        }
    }
    walk(0, bytes.size, 0, false)
    return slides.map { it.toString() }.filter { it.isNotBlank() }.ifEmpty { listOf("") }
}

internal class LegacyPpt(input: InputStream) : Deck {
    private val slides: List<String> = pptText(CompoundFile(readBounded(input)).stream("PowerPoint Document"))
    override val count get() = slides.size

    override fun render(index: Int, pixels: Int): Bitmap {
        val width = pixels.coerceIn(320, 4096)
        val height = (width * 9 / 16).coerceAtLeast(1)
        val bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888)
        val canvas = Canvas(bitmap)
        canvas.drawColor(Color.rgb(248, 246, 240))
        val margin = width * .07f
        val lines = slides.getOrElse(index) { "" }.split('\n')
        val title = lines.firstOrNull().orEmpty().takeIf { it.isNotBlank() } ?: "Slide ${index + 1}"
        val body = lines.drop(1).joinToString("\n").trim()
        var top = height * .07f
        val titlePaint = TextPaint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Color.rgb(20, 34, 52)
            textSize = height * .075f
            isFakeBoldText = true
        }
        val layoutWidth = (width - margin * 2).toInt().coerceAtLeast(1)
        val titleLayout = StaticLayout.Builder.obtain(title, 0, title.length, titlePaint, layoutWidth)
            .setAlignment(Layout.Alignment.ALIGN_NORMAL).setIncludePad(false).setMaxLines(3).build()
        canvas.save()
        canvas.translate(margin, top)
        titleLayout.draw(canvas)
        canvas.restore()
        top += titleLayout.height + height * .045f
        val bodyWidth = layoutWidth - (margin * .5f).toInt().coerceAtLeast(0)
        val bodyPaint = TextPaint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Color.rgb(38, 46, 58)
            textSize = height * .043f
        }
        val content = body.ifBlank { "(No readable text on this slide)" }
        val bodyLayout = StaticLayout.Builder.obtain(content, 0, content.length, bodyPaint, bodyWidth)
            .setAlignment(Layout.Alignment.ALIGN_NORMAL).setIncludePad(false).setMaxLines(40).build()
        canvas.save()
        canvas.clipRect(margin, top, width - margin, height - height * .08f)
        canvas.translate(margin, top)
        bodyLayout.draw(canvas)
        canvas.restore()
        val footer = TextPaint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Color.rgb(110, 118, 130)
            textSize = height * .026f
        }
        canvas.drawText("Legacy PPT text view · ${index + 1} / ${count}",
            margin, height - height * .035f, footer)
        return bitmap
    }
}
