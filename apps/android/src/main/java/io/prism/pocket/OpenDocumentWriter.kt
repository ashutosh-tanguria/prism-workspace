package io.prism.pocket

import java.io.ByteArrayOutputStream
import java.util.zip.CRC32
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream

/** Content copies without external references or macros. */
internal object OpenDocumentWriter {
    private const val mime = "application/vnd.oasis.opendocument."
    private fun escaped(s: String) = OfficePackage.xmlEscape(s)
    private fun text(s: String) = escaped(s).replace(" ","<text:s/>").replace("\t","<text:tab/>")
        .replace("\n","<text:line-break/>")

    private fun pack(kind: String, body: StringBuilder): ByteArray {
        val type = mime+kind
        val content = """<office:document-content office:version="1.3"
            xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"
            xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"
            xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0"
            xmlns:of="urn:oasis:names:tc:opendocument:xmlns:of:1.2">
            <office:body><office:$kind>$body</office:$kind></office:body></office:document-content>""".toByteArray()
        require(content.size <= 8 shl 20) { "OpenDocument content exceeds 8 MiB" }
        val manifest = """<manifest:manifest xmlns:manifest="urn:oasis:names:tc:opendocument:xmlns:manifest:1.0" manifest:version="1.3">
            <manifest:file-entry manifest:full-path="/" manifest:media-type="$type" manifest:version="1.3"/>
            <manifest:file-entry manifest:full-path="content.xml" manifest:media-type="text/xml"/>
            </manifest:manifest>"""
        val bytes = ByteArrayOutputStream()
        ZipOutputStream(bytes).use { zip ->
            val header = type.toByteArray()
            zip.putNextEntry(ZipEntry("mimetype").apply {
                method = ZipEntry.STORED
                size = header.size.toLong()
                compressedSize = size
                crc = CRC32().apply { update(header) }.value
            })
            zip.write(header)
            zip.closeEntry()
            for ((path,data) in listOf("content.xml" to content, "META-INF/manifest.xml" to manifest.toByteArray())) {
                zip.putNextEntry(ZipEntry(path))
                zip.write(data)
                zip.closeEntry()
            }
        }
        return bytes.toByteArray()
    }

    fun document(model: DocxModel): ByteArray {
        val body = StringBuilder()
        for (p in model.paragraphs) {
            val level = when (p.style) { "Heading1" -> 1; "Heading2" -> 2; else -> 0 }
            if (p.list) body.append("<text:list><text:list-item>")
            body.append(if (level==0) "<text:p>" else """<text:h text:outline-level="$level">""")
            body.append(text(p.text))
            body.append(if (level==0) "</text:p>" else "</text:h>")
            if (p.list) body.append("</text:list-item></text:list>")
            require(body.length <= 8 shl 20)
        }
        return pack("text",body)
    }

    private val refs = Regex("""(?<![A-Za-z0-9_])([$]?[A-Za-z]{1,3}[$]?[1-9][0-9]*)(?::([$]?[A-Za-z]{1,3}[$]?[1-9][0-9]*))?(?![A-Za-z0-9_(])""")
    private fun cell(value: String): String {
        if (value.startsWith("=")) {
            val raw = value.drop(1)
            val expression = refs.replace(raw) { match ->
                val first = match.groupValues[1].uppercase()
                val last = match.groupValues[2].uppercase()
                require(SheetRefs.parse(first) != null && (last.isEmpty() || SheetRefs.parse(last)!=null))
                if (last.isEmpty()) "[.$first]" else "[.$first:.$last]"
            }.replace(',',';')
            val encoded = "of:=$expression"
            require(OpenDocument.localFormula(encoded).equals(value,true)) { "Use XLSX for this formula" }
            return """<table:table-cell table:formula="${escaped(encoded)}"/>"""
        }
        if (value.equals("TRUE",true) || value.equals("FALSE",true))
            return """<table:table-cell office:value-type="boolean" office:boolean-value="${value.lowercase()}"/>"""
        if (value.toDoubleOrNull()?.isFinite()==true && value.matches(Regex("-?(0|[1-9][0-9]*)([.][0-9]+)?([eE][+-]?[0-9]+)?")))
            return """<table:table-cell office:value-type="float" office:value="$value"/>"""
        return """<table:table-cell office:value-type="string"><text:p>${text(value.removePrefix("'"))}</text:p></table:table-cell>"""
    }

    fun workbook(book: SheetWorkbook): ByteArray {
        val body = StringBuilder()
        for (sheet in book.sheets) {
            body.append("""<table:table table:name="${escaped(sheet.name)}"><table:table-column/>""")
            val entries = sheet.cells.map { (ref,data) ->
                val (col,row) = requireNotNull(SheetRefs.parse(ref))
                Triple(row,col,data.input)
            }.sortedWith(compareBy({ it.first }, { it.second }))
            var row = 0
            var column = 0
            for ((r,c,input) in entries) {
                require(input.length<=1024) { "Use XLSX for cells longer than 1024 characters" }
                if (row!=r) {
                    if (row>0) body.append("</table:table-row>")
                    if (r>row+1) body.append("""<table:table-row table:number-rows-repeated="${r-row-1}"><table:table-cell/></table:table-row>""")
                    body.append("<table:table-row>")
                    row = r
                    column = 0
                }
                if (c>column+1) body.append("""<table:table-cell table:number-columns-repeated="${c-column-1}"/>""")
                body.append(cell(input))
                column = c
                require(body.length<=8 shl 20)
            }
            if (row==0) body.append("<table:table-row><table:table-cell/>")
            body.append("</table:table-row></table:table>")
        }
        return pack("spreadsheet",body)
    }
}
