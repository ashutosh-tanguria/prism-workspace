package io.prism.pocket

import java.io.StringReader
import javax.xml.parsers.SAXParserFactory
import org.xml.sax.Attributes
import org.xml.sax.InputSource
import org.xml.sax.helpers.DefaultHandler

/** Local content copies. No resource resolution, scripts or external formula references. */
internal object OpenDocument {
    private const val mime = "application/vnd.oasis.opendocument."
    private const val office = "urn:oasis:names:tc:opendocument:xmlns:office:1.0"
    private const val text = "urn:oasis:names:tc:opendocument:xmlns:text:1.0"
    private const val table = "urn:oasis:names:tc:opendocument:xmlns:table:1.0"
    private const val draw = "urn:oasis:names:tc:opendocument:xmlns:drawing:1.0"
    private const val warning = "Content copy only. Keep the original for layout, styles and embedded objects."

    fun document(parts: Map<String,ByteArray>): DocxModel {
        val data = parse(parts,"text")
        require(data.paragraphs.isNotEmpty()) { "No editable ODT paragraphs" }
        return DocxModel(data.paragraphs, warnings = listOf(warning))
    }

    fun workbook(parts: Map<String,ByteArray>): Pair<SheetWorkbook,List<String>> {
        val data = parse(parts,"spreadsheet")
        require(data.sheets.isNotEmpty()) { "No editable sheets" }
        return SheetWorkbook(data.sheets) to listOf(warning)
    }

    fun slides(bytes: ByteArray): List<String> {
        val slides = parse(OfficePackage.readZip(bytes),"presentation").slides
        require(slides.isNotEmpty()) { "No ODP pages" }
        return slides
    }

    private val functions = setOf("SUM","AVERAGE","COUNT","MIN","MAX","ABS","ROUND","IF","AND","OR","DATE")
    private val call = Regex("[A-Za-z][A-Za-z0-9]*\\s*\\(")
    fun localFormula(expr: String): String {
        require(expr.length in 5..1024 && expr.startsWith("of:="))
        val raw = expr.drop(4).replace("[.", "").replace(":.",":").replace("]","")
        require(raw.all { it in "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz$+-*/().:; %<>=^" } &&
            call.findAll(raw).all { it.value.dropLast(1).trim().uppercase() in functions }) {
            "Unsupported OpenFormula expression. Use XLSX or open on desktop."
        }
        return "="+raw.replace(';',',')
    }

    private fun parse(parts: Map<String,ByteArray>, kind: String): Reader {
        require(parts["mimetype"]?.decodeToString()?.trim() == mime+kind) { "Wrong OpenDocument type" }
        val xml = requireNotNull(parts["content.xml"]).decodeToString(throwOnInvalidSequence = true)
        require("<!DOCTYPE" !in xml && "<!ENTITY" !in xml && '\u0000' !in xml) { "Unsupported OpenDocument XML" }
        val handler = Reader(kind)
        SAXParserFactory.newInstance().apply { isNamespaceAware = true }.newSAXParser()
            .parse(InputSource(StringReader(xml)), handler)
        return handler
    }

    private class Reader(val kind: String) : DefaultHandler() {
        val paragraphs = mutableListOf<DocParagraph>()
        val sheets = mutableListOf<SheetData>()
        val slides = mutableListOf<String>()
        var depth = 0
        var active = false
        var listDepth = 0
        var noteDepth = 0
        var inParagraph = false
        var heading = "Normal"
        val line = StringBuilder()
        val block = StringBuilder()
        var row = 1
        var column = 1
        var rows = 1
        var columns = 1
        var cellValue: String? = null
        var inCell = false
        var total = 0L
        var cells = 0

        override fun resolveEntity(publicId: String?, systemId: String?) = error("External XML is unsupported")

        fun repeatCount(value: String?, max: Int): Int =
            if (value == null) 1 else value.toInt().also { require(it in 1..max) }

        override fun startElement(uri: String, name: String, q: String, a: Attributes) {
            require(++depth <= 64)
            if (uri == office && name == kind) active = true
            if (!active) return
            when {
                uri == draw && name == "page" -> block.clear()
                name == "notes" -> noteDepth++
                uri == text && name == "list-item" -> listDepth++
                uri == text && (name == "p" || name == "h") -> {
                    require(!inParagraph) { "Nested text needs desktop preview" }
                    inParagraph = true
                    heading = if (name == "p") "Normal" else if (a.getValue(text,"outline-level") == "1") "Heading1" else "Heading2"
                    line.clear()
                }
                inParagraph && uri == text && name == "s" -> line.append(" ".repeat(repeatCount(a.getValue(text,"c"),8192)))
                inParagraph && uri == text && name == "tab" -> line.append('\t')
                inParagraph && uri == text && name == "line-break" -> line.append('\n')
                uri == table && name == "table" && kind == "spreadsheet" -> {
                    require(!inCell && sheets.size < 64)
                    val title = requireNotNull(a.getValue(table,"name"))
                    require(title.length in 1..31 && sheets.none { it.name.equals(title,true) } &&
                        title.none { it in "[]:*?/\\" || it.isISOControl() }) { "Unsupported sheet name" }
                    sheets.add(SheetData(title))
                    row = 1
                }
                uri == table && name == "table-row" && kind == "spreadsheet" -> {
                    rows = repeatCount(a.getValue(table,"number-rows-repeated"),1048576)
                    require(row.toLong()+rows <= 1048577)
                    column = 1
                }
                uri == table && name in listOf("table-cell","covered-table-cell") && kind == "spreadsheet" -> {
                    require(!inCell && sheets.isNotEmpty())
                    inCell = true
                    block.clear()
                    columns = repeatCount(a.getValue(table,"number-columns-repeated"),16384)
                    require(column+columns <= 16385)
                    val expr = a.getValue(table,"formula")
                    cellValue = when {
                        expr != null -> {
                            require(rows == 1 && columns == 1)
                            localFormula(expr)
                        }
                        else -> when (a.getValue(office,"value-type")) {
                            "float","currency","percentage" -> requireNotNull(a.getValue(office,"value")).also { require(it.toDouble().isFinite()) }
                            "boolean" -> if (requireNotNull(a.getValue(office,"boolean-value")).toBooleanStrict()) "TRUE" else "FALSE"
                            "date" -> "'"+requireNotNull(a.getValue(office,"date-value"))
                            null,"string" -> a.getValue(office,"string-value")?.let { "'$it" }
                            else -> error("Unsupported ODS cell type")
                        }
                    }
                }
            }
            require(line.length <= 65536)
        }

        override fun characters(chars: CharArray, start: Int, length: Int) {
            if (inParagraph) {
                require(line.length+length <= 65536)
                line.append(chars,start,length)
            }
        }

        override fun endElement(uri: String, name: String, q: String) {
            depth--
            if (!active) return
            when {
                uri == office && name == kind -> active = false
                name == "notes" -> noteDepth--
                uri == text && name == "list-item" -> listDepth--
                uri == text && (name == "p" || name == "h") -> {
                    inParagraph = false
                    total += line.length
                    require(total <= 4_000_000)
                    if (kind == "text") {
                        require(paragraphs.size < 50000)
                        paragraphs.add(DocParagraph(line.toString(), heading, list = listDepth>0))
                    } else if (noteDepth==0) {
                        if (block.isNotEmpty()) block.append('\n')
                        block.append(line)
                        require(block.length <= 65536)
                    }
                }
                uri == draw && name == "page" && kind == "presentation" -> {
                    require(slides.size < 1000)
                    slides.add(block.toString())
                }
                uri == table && name == "table-row" && kind == "spreadsheet" -> row += rows
                uri == table && name in listOf("table-cell","covered-table-cell") && inCell -> {
                    val value = cellValue ?: block.takeIf { it.isNotEmpty() }?.let { "'$it" }
                    if (value != null) {
                        val count = rows.toLong()*columns
                        total += count*value.length
                        require(count+cells <= 100000 && total <= 8_000_000 && value.length <= 8192)
                        cells += count.toInt()
                        for (r in row until row+rows) for (c in column until column+columns)
                            sheets.last().cells[SheetRefs.colName(c)+r] = SheetCell(value)
                    }
                    column += columns
                    inCell = false
                }
            }
        }
    }
}
