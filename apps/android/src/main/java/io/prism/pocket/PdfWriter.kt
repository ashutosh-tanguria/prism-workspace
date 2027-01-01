package io.prism.pocket

import android.graphics.RectF
import java.io.ByteArrayOutputStream
import java.security.SecureRandom
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.TimeZone

internal data class PdfTextOp(
    val x: Float,
    val y: Float,
    val size: Float,
    val text: String,
    val color: Int = 0xFF111827.toInt(),
    val invisible: Boolean = false,
    val bold: Boolean = false
)

internal data class PdfLinkAnnotation(
    val rect: RectF,
    val uri: String? = null,
    val page: Int? = null
)

internal data class PdfBookmark(val title: String, val page: Int)

internal data class PdfMetadata(
    val title: String = "",
    val author: String = "",
    val subject: String = "",
    val keywords: String = "",
    val creator: String = "PRISM Pocket"
)

internal data class PdfPassword(
    val userPassword: String,
    val ownerPassword: String = ""
)

internal data class PdfImagePage(
    val width: Float,
    val height: Float,
    val jpeg: ByteArray? = null,
    val pixelWidth: Int = 0,
    val pixelHeight: Int = 0,
    val background: Int? = 0xFFFFFFFF.toInt(),
    val text: List<PdfTextOp> = emptyList(),
    val links: List<PdfLinkAnnotation> = emptyList(),
    val imageRect: RectF? = null
)

/** A bounded, self-contained PDF 1.7 writer with metadata, outlines, links and R3 encryption. */
internal object PdfWriter {
    fun build(
        pages: List<PdfImagePage>,
        metadata: PdfMetadata = PdfMetadata(),
        bookmarks: List<PdfBookmark> = emptyList(),
        security: PdfPassword? = null
    ): ByteArray {
        require(pages.isNotEmpty()) { "A PDF needs at least one page" }
        require(pages.size <= 500) { "PDF export is limited to 500 pages" }
        val totalJpeg = pages.sumOf { it.jpeg?.size ?: 0 }
        require(totalJpeg <= 160 shl 20) { "PDF images exceed the 160 MiB local limit" }
        val fileId = ByteArray(16).also { SecureRandom().nextBytes(it) }
        val crypto = security?.takeIf { it.userPassword.isNotEmpty() || it.ownerPassword.isNotEmpty() }
            ?.let { PdfSecurity.create(it.userPassword, it.ownerPassword, fileId) }

        val catalogObj = 1
        val pagesObj = 2
        val f1Obj = 3
        val f2Obj = 4
        val infoObj = 5
        val encryptObj = if (crypto != null) 6 else 0
        var next = if (crypto != null) 7 else 6

        val outlineRootObj = if (bookmarks.isNotEmpty()) next++ else 0
        val outlineItems = if (bookmarks.isNotEmpty()) bookmarks.map { next++ } else emptyList()

        data class AnnotPlan(val obj: Int, val target: PdfLinkAnnotation)
        data class PagePlan(
            val page: PdfImagePage,
            val obj: Int,
            val contentObj: Int,
            val imageObj: Int,
            val annots: List<AnnotPlan>
        )
        val plans = ArrayList<PagePlan>(pages.size)
        for (p in pages) {
            require(p.width in 8f..20000f && p.height in 8f..20000f) { "Invalid PDF page size" }
            require(p.width * p.height <= 400_000_000f) { "PDF page exceeds the local size limit" }
            val pageObj = next++
            val contentObj = next++
            val imageObj = if (p.jpeg != null) next++ else 0
            val annots = p.links.map { AnnotPlan(next++, it) }
            plans.add(PagePlan(p, pageObj, contentObj, imageObj, annots))
        }
        val pageObjectIndex = HashMap<Int, Int>()
        plans.forEachIndexed { i, plan -> pageObjectIndex[i] = plan.obj }

        val objects = HashMap<Int, ByteArray>()
        fun put(num: Int, body: ByteArray) { objects[num] = body }
        fun id(text: String): ByteArray = text.toByteArray(Charsets.ISO_8859_1)

        val kids = plans.joinToString(" ") { "${it.obj} 0 R" }
        put(catalogObj, id("<< /Type /Catalog /Pages $pagesObj 0 R" +
            (if (outlineRootObj != 0) " /Outlines $outlineRootObj 0 R /PageMode /UseOutlines" else "") + " >>"))
        put(pagesObj, id("<< /Type /Pages /Kids [$kids] /Count ${plans.size} >>"))
        put(f1Obj, id("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>"))
        put(f2Obj, id("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold /Encoding /WinAnsiEncoding >>"))

        val now = SimpleDateFormat("'D:'yyyyMMddHHmmss'Z'", Locale.US).apply {
            timeZone = TimeZone.getTimeZone("UTC")
        }.format(Date())
        fun pdfString(text: String, objNum: Int): String {
            val raw = (text.toByteArray(Charsets.ISO_8859_1).let { bytes -> bytes }).let { bytes ->
                // PDF metadata is UTF-16BE with BOM so non-Latin titles survive.
                val out = ByteArrayOutputStream()
                out.write(0xFE); out.write(0xFF)
                for (ch in text) {
                    out.write(ch.code shr 8); out.write(ch.code and 255)
                }
                out.toByteArray()
            }
            val data = crypto?.encrypt(raw, objNum) ?: raw
            return "<${hex(data)}>"
        }
        val info = StringBuilder("<< /Producer ")
            .append(pdfString("PRISM Pocket", infoObj))
            .append(" /Creator ").append(pdfString(metadata.creator, infoObj))
            .append(" /CreationDate ").append(pdfString(now, infoObj))
            .append(" /ModDate ").append(pdfString(now, infoObj))
            .append(" /Title ").append(pdfString(metadata.title, infoObj))
            .append(" /Author ").append(pdfString(metadata.author, infoObj))
            .append(" /Subject ").append(pdfString(metadata.subject, infoObj))
            .append(" /Keywords ").append(pdfString(metadata.keywords, infoObj))
            .append(" >>")
        put(infoObj, id(info.toString()))
        if (crypto != null) {
            put(encryptObj, id(crypto.encryptDictBody))
        }

        if (outlineRootObj != 0) {
            val first = outlineItems.first()
            val last = outlineItems.last()
            put(outlineRootObj, id("<< /Type /Outlines /First $first 0 R /Last $last 0 R /Count ${outlineItems.size} >>"))
            outlineItems.forEachIndexed { i, objNum ->
                val item = bookmarks[i]
                val pageIndex = item.page.coerceIn(0, plans.size - 1)
                val pageObj = pageObjectIndex.getValue(pageIndex)
                val sb = StringBuilder("<< /Title ")
                sb.append(pdfString(item.title.ifBlank { "Page ${pageIndex + 1}" }, objNum))
                sb.append(" /Parent $outlineRootObj 0 R")
                if (i > 0) sb.append(" /Prev ${outlineItems[i - 1]} 0 R")
                if (i + 1 < outlineItems.size) sb.append(" /Next ${outlineItems[i + 1]} 0 R")
                sb.append(" /Dest [$pageObj 0 R /Fit] >>")
                put(objNum, id(sb.toString()))
            }
        }

        for (plan in plans) {
            val p = plan.page
            val content = ByteArrayOutputStream()
            fun content(s: String) { content.write(s.toByteArray(Charsets.ISO_8859_1)) }
            if (p.jpeg == null || p.background != null) {
                val c = p.background ?: 0xFFFFFFFF.toInt()
                content("${rgb(c, 16)} ${rgb(c, 8)} ${rgb(c, 0)} rg 0 0 ${num(p.width)} ${num(p.height)} re f\n")
            }
            if (p.jpeg != null && plan.imageObj != 0) {
                val rect = p.imageRect ?: RectF(0f, 0f, p.width, p.height)
                content("q ${num(rect.width())} 0 0 ${num(rect.height())} ${num(rect.left)} ${num(p.height - rect.bottom)} cm /Im0 Do Q\n")
            }
            for (op in p.text) {
                val clean = op.text.replace('\n', ' ').replace('\r', ' ').trim()
                if (clean.isEmpty()) continue
                val size = op.size.coerceIn(3f, 300f)
                val font = if (op.bold) "F2" else "F1"
                content("${rgb(op.color, 16)} ${rgb(op.color, 8)} ${rgb(op.color, 0)} rg\n")
                // Keep the recognized Unicode string for extraction, including characters
                // outside the built-in PDF font's WinAnsi encoding.
                if (op.invisible) content("/Span << /ActualText <FEFF${hex(clean.toByteArray(Charsets.UTF_16BE))}> >> BDC\n")
                content("BT /$font ${num(size)} Tf ")
                if (op.invisible) content("3 Tr ") else content("0 Tr ")
                content("1 0 0 1 ${num(op.x)} ${num(op.y)} Tm <${hex(encodeWinAnsi(clean))}> Tj ET\n")
                if (op.invisible) content("EMC\n")
            }
            val contentBytes = content.toByteArray()
            val stream = crypto?.encrypt(contentBytes, plan.contentObj) ?: contentBytes
            val streamOut = ByteArrayOutputStream()
            streamOut.write(id("<< /Length ${stream.size} >>\nstream\n"))
            streamOut.write(stream)
            streamOut.write(id("\nendstream"))
            put(plan.contentObj, streamOut.toByteArray())

            if (p.jpeg != null && plan.imageObj != 0) {
                val jpeg = crypto?.encrypt(p.jpeg, plan.imageObj) ?: p.jpeg
                val imgOut = ByteArrayOutputStream()
                imgOut.write(id("<< /Type /XObject /Subtype /Image /Width ${p.pixelWidth.coerceAtLeast(1)} " +
                    "/Height ${p.pixelHeight.coerceAtLeast(1)} /ColorSpace /DeviceRGB /BitsPerComponent 8 " +
                    "/Filter /DCTDecode /Length ${jpeg.size} >>\nstream\n"))
                imgOut.write(jpeg)
                imgOut.write(id("\nendstream"))
                put(plan.imageObj, imgOut.toByteArray())
            }

            for (ann in plan.annots) {
                val a = ann.target
                val sb = StringBuilder("<< /Type /Annot /Subtype /Link /Rect [")
                sb.append("${num(a.rect.left)} ${num(a.rect.top)} ${num(a.rect.right)} ${num(a.rect.bottom)}] ")
                sb.append("/Border [0 0 0] ")
                if (a.uri != null) {
                    val raw = a.uri.toByteArray(Charsets.UTF_8)
                    val enc = crypto?.encrypt(raw, ann.obj) ?: raw
                    sb.append("/A << /S /URI /URI <${hex(enc)}> >> ")
                } else if (a.page != null) {
                    val target = pageObjectIndex.getValue(a.page.coerceIn(0, plans.size - 1))
                    sb.append("/Dest [$target 0 R /Fit] ")
                }
                sb.append(">>")
                put(ann.obj, id(sb.toString()))
            }

            val sb = StringBuilder("<< /Type /Page /Parent $pagesObj 0 R ")
            sb.append("/MediaBox [0 0 ${num(p.width)} ${num(p.height)}] ")
            sb.append("/Resources << /Font << /F1 $f1Obj 0 R /F2 $f2Obj 0 R >>")
            if (plan.imageObj != 0) sb.append(" /XObject << /Im0 ${plan.imageObj} 0 R >>")
            sb.append(" >> /Contents ${plan.contentObj} 0 R")
            if (plan.annots.isNotEmpty())
                sb.append(" /Annots [${plan.annots.joinToString(" ") { "${it.obj} 0 R" }}]")
            sb.append(" >>")
            put(plan.obj, id(sb.toString()))
        }

        val maxObj = objects.keys.maxOrNull() ?: 0
        val out = ByteArrayOutputStream()
        out.write(id("%PDF-1.7\n"))
        out.write(byteArrayOf('%'.code.toByte(), 0xE2.toByte(), 0xE3.toByte(), 0xCF.toByte(), 0xD3.toByte(), '\n'.code.toByte()))
        val offsets = IntArray(maxObj + 1)
        for (n in 1..maxObj) {
            offsets[n] = out.size()
            out.write(id("$n 0 obj\n"))
            out.write(objects[n] ?: id("null"))
            out.write(id("\nendobj\n"))
        }
        val xref = out.size()
        out.write(id("xref\n0 ${maxObj + 1}\n"))
        out.write(id("0000000000 65535 f \n"))
        for (n in 1..maxObj) {
            out.write(id(String.format(Locale.US, "%010d 00000 n \n", offsets[n])))
        }
        val trailer = StringBuilder("trailer\n<< /Size ${maxObj + 1} /Root $catalogObj 0 R /Info $infoObj 0 R")
        if (crypto != null) trailer.append(" /Encrypt $encryptObj 0 R")
        trailer.append(" /ID [<${hex(fileId)}><${hex(fileId)}>] >>\nstartxref\n$xref\n%%EOF\n")
        out.write(id(trailer.toString()))
        return out.toByteArray()
    }

    private fun rgb(color: Int, shift: Int): String =
        num(((color shr shift) and 255) / 255f)

    private fun num(v: Float): String {
        val s = String.format(Locale.US, "%.4f", if (v.isFinite()) v else 0f)
        val trimmed = s.trimEnd('0').trimEnd('.')
        return if (trimmed == "-0" || trimmed.isEmpty()) "0" else trimmed
    }

    private fun hex(bytes: ByteArray): String = bytes.joinToString("") { "%02x".format(it) }

    private fun encodeWinAnsi(text: String): ByteArray {
        val out = ByteArrayOutputStream(text.length)
        for (ch in text) {
            val c = ch.code
            val b = when (c) {
                in 0x20..0x7E, in 0xA0..0xFF -> c
                0x20AC -> 0x80
                0x201A -> 0x82
                0x192 -> 0x83
                0x201E -> 0x84
                0x2026 -> 0x85
                0x2020 -> 0x86
                0x2021 -> 0x87
                0x02C6 -> 0x88
                0x2030 -> 0x89
                0x0160 -> 0x8A
                0x2039 -> 0x8B
                0x0152 -> 0x8C
                0x017D -> 0x8E
                0x2018 -> 0x91
                0x2019 -> 0x92
                0x201C -> 0x93
                0x201D -> 0x94
                0x2022 -> 0x95
                0x2013 -> 0x96
                0x2014 -> 0x97
                0x02DC -> 0x98
                0x2122 -> 0x99
                0x0161 -> 0x9A
                0x203A -> 0x9B
                0x0153 -> 0x9C
                0x017E -> 0x9E
                0x0178 -> 0x9F
                else -> '?'.code
            }
            out.write(b)
        }
        return out.toByteArray()
    }
}
