package io.prism.pocket

import android.util.Xml
import org.xmlpull.v1.XmlPullParser
import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import java.io.InputStream
import java.util.Locale
import java.util.zip.ZipInputStream
import java.util.zip.ZipOutputStream
import kotlin.math.abs
import kotlin.math.pow
import kotlin.math.sqrt

internal object OfficePackage {
    private const val MAX_ENTRIES = 1024
    private const val MAX_ENTRY = 16 shl 20
    private const val MAX_TOTAL = 64 shl 20

    fun readZip(bytes: ByteArray, limitTotal: Int = MAX_TOTAL): Map<String, ByteArray> {
        val out = LinkedHashMap<String, ByteArray>()
        var total = 0
        ZipInputStream(ByteArrayInputStream(bytes)).use { zip ->
            var count = 0
            while (true) {
                val entry = zip.nextEntry ?: break
                require(++count <= MAX_ENTRIES) { "Archive has too many entries" }
                if (entry.isDirectory) continue
                val name = entry.name
                require(!name.startsWith("/") && !name.contains("..") && !name.contains('\\')) {
                    "Unsafe archive path"
                }
                val data = ByteArrayOutputStream()
                val buf = ByteArray(32768)
                while (true) {
                    val n = zip.read(buf)
                    if (n < 0) break
                    total += n
                    require(data.size() + n <= MAX_ENTRY && total <= limitTotal) { "Archive exceeds local size limits" }
                    data.write(buf, 0, n)
                }
                require(name !in out) { "Duplicate Office part" }
                out[name] = data.toByteArray()
            }
        }
        return out
    }

    fun writeZip(entries: List<Pair<String, ByteArray>>): ByteArray {
        val out = ByteArrayOutputStream()
        ZipOutputStream(out).use { zip ->
            for ((name, data) in entries) {
                zip.putNextEntry(java.util.zip.ZipEntry(name))
                zip.write(data)
                zip.closeEntry()
            }
        }
        return out.toByteArray()
    }

    fun xmlEscape(text: String): String = buildString(text.length + 16) {
        for (ch in text) when (ch) {
            '&' -> append("&amp;")
            '<' -> append("&lt;")
            '>' -> append("&gt;")
            '\"' -> append("&quot;")
            '\'' -> append("&apos;")
            else -> if (ch == '\t' || ch == '\n' || ch == '\r' || ch >= ' ') append(ch)
        }
    }

    fun parser(bytes: ByteArray): XmlPullParser = Xml.newPullParser().apply {
        setFeature(XmlPullParser.FEATURE_PROCESS_NAMESPACES, false)
        setInput(ByteArrayInputStream(bytes), "UTF-8")
    }

    fun local(parser: XmlPullParser): String = parser.name.orEmpty().substringAfter(':')

    fun attr(parser: XmlPullParser, localName: String): String? {
        for (i in 0 until parser.attributeCount) {
            val name = parser.getAttributeName(i).orEmpty()
            if (name == localName || name.endsWith(":$localName")) return parser.getAttributeValue(i)
        }
        return null
    }
}

// ------------------------------- DOCX ---------------------------------

internal data class DocParagraph(
    var text: String,
    var style: String = "Normal",
    var alignment: String = "left",
    var list: Boolean = false,
    var bold: Boolean = false,
    var italic: Boolean = false,
    var underline: Boolean = false,
    var strike: Boolean = false
)

internal data class DocxModel(
    val paragraphs: MutableList<DocParagraph>,
    val title: String = "",
    val warnings: List<String> = emptyList()
)

internal object DocxEngine {
    private const val W = "http://schemas.openxmlformats.org/wordprocessingml/2006/main"

    fun parse(bytes: ByteArray): DocxModel {
        val parts = OfficePackage.readZip(bytes)
        if ("mimetype" in parts && "content.xml" in parts) return OpenDocument.document(parts)
        val document = parts["word/document.xml"] ?: error("DOCX is missing word/document.xml")
        val warnings = ArrayList<String>()
        var tables = 0; var images = 0; var drawings = 0; var hyperlinks = 0
        val paragraphs = ArrayList<DocParagraph>()
        var current: DocParagraph? = null
        var runBold = false; var runItalic = false; var runUnderline = false; var runStrike = false
        var inRunProps = false; var inParaProps = false
        var inTable = 0
        val parser = OfficePackage.parser(document)
        var event = parser.eventType
        while (event != XmlPullParser.END_DOCUMENT) {
            when (event) {
                XmlPullParser.START_TAG -> {
                    when (OfficePackage.local(parser)) {
                        "tbl" -> { tables++; inTable++ }
                        "p" -> {
                            current = DocParagraph(if (inTable > 0) "Table row: " else "")
                            runBold = false; runItalic = false; runUnderline = false; runStrike = false
                        }
                        "pPr" -> inParaProps = true
                        "rPr" -> inRunProps = true
                        "pStyle" -> if (current != null) current?.style = OfficePackage.attr(parser, "val") ?: "Normal"
                        "jc" -> if (current != null) current?.alignment =
                            when (OfficePackage.attr(parser, "val")) { "center" -> "center"; "right", "end" -> "right"; "both" -> "justify"; else -> "left" }
                        "numPr" -> if (current != null) current?.list = true
                        "b" -> {
                            val v = OfficePackage.attr(parser, "val")
                            val bold = v == null || v != "0" && v != "false"
                            if (inRunProps) runBold = bold else if (current != null) current?.bold = bold
                        }
                        "i" -> {
                            val v = OfficePackage.attr(parser, "val")
                            val italic = v == null || v != "0" && v != "false"
                            if (inRunProps) runItalic = italic else if (current != null) current?.italic = italic
                        }
                        "u" -> {
                            val v = OfficePackage.attr(parser, "val")
                            val under = v == null || (v != "none" && v != "0" && v != "false")
                            if (inRunProps) runUnderline = under else if (current != null) current?.underline = under
                        }
                        "strike" -> {
                            val v = OfficePackage.attr(parser, "val")
                            val struck = v == null || (v != "0" && v != "false")
                            if (inRunProps) runStrike = struck else if (current != null) current?.strike = struck
                        }
                        "t" -> {
                            val text = parser.nextText()
                            current?.text = (current?.text ?: "") + text
                            if (current != null) {
                                if (runBold && !current!!.bold) current!!.bold = true
                                if (runItalic && !current!!.italic) current!!.italic = true
                                if (runUnderline && !current!!.underline) current!!.underline = true
                                if (runStrike && !current!!.strike) current!!.strike = true
                            }
                        }
                        "tab" -> current?.text = (current?.text ?: "") + "\t"
                        "br" -> current?.text = (current?.text ?: "") + "\n"
                        "drawing" -> { drawings++; images++ }
                        "pict" -> images++
                        "hyperlink" -> hyperlinks++
                    }
                }
                XmlPullParser.END_TAG -> {
                    when (OfficePackage.local(parser)) {
                        "tbl" -> if (inTable > 0) inTable--
                        "pPr" -> inParaProps = false
                        "rPr" -> { inRunProps = false; runBold = false; runItalic = false; runUnderline = false; runStrike = false }
                        "p" -> {
                            current?.let { p ->
                                if (p.text.isNotBlank() || paragraphs.isEmpty()) paragraphs.add(p)
                            }
                            current = null
                        }
                    }
                }
            }
            event = parser.next()
        }
        if (tables > 0) warnings.add("$tables table${if (tables == 1) "" else "s"} imported as editable rows")
        if (images > 0) warnings.add("$images image${if (images == 1) "" else "s"} not rendered in this mobile subset")
        if (hyperlinks > 0) warnings.add("$hyperlinks link${if (hyperlinks == 1) "" else "s"} kept as text")
        val title = parts["docProps/core.xml"]?.let { raw ->
            runCatching {
                val p = OfficePackage.parser(raw)
                var result = ""
                while (true) {
                    val ev = p.next()
                    if (ev == XmlPullParser.END_DOCUMENT) break
                    if (ev == XmlPullParser.START_TAG && OfficePackage.local(p) == "title") result = p.nextText()
                }
                result
            }.getOrDefault("")
        }.orEmpty()
        if (paragraphs.isEmpty()) paragraphs.add(DocParagraph(""))
        return DocxModel(paragraphs, title, warnings)
    }

    fun write(model: DocxModel): ByteArray {
        require(model.paragraphs.isNotEmpty()) { "Document needs at least one paragraph" }
        require(model.paragraphs.size <= 50_000) { "Document is too large" }
        val body = StringBuilder()
        for (p in model.paragraphs) {
            body.append("<w:p><w:pPr>")
            if (p.style != "Normal" && p.style.isNotBlank()) body.append("<w:pStyle w:val=\"${OfficePackage.xmlEscape(p.style)}\"/>")
            if (p.alignment != "left" && p.alignment.isNotBlank()) body.append("<w:jc w:val=\"${OfficePackage.xmlEscape(p.alignment)}\"/>")
            if (p.list) body.append("<w:numPr><w:ilvl w:val=\"0\"/><w:numId w:val=\"1\"/></w:numPr>")
            if (p.bold || p.italic || p.underline || p.strike) {
                body.append("<w:rPr>")
                if (p.bold) body.append("<w:b/>")
                if (p.italic) body.append("<w:i/>")
                if (p.underline) body.append("<w:u w:val=\"single\"/>")
                if (p.strike) body.append("<w:strike/>")
                body.append("</w:rPr>")
            }
            body.append("</w:pPr>")
            body.append("<w:r>")
            if (p.bold || p.italic || p.underline || p.strike || p.style == "Heading1" || p.style == "Heading2") {
                body.append("<w:rPr>")
                if (p.bold || p.style.startsWith("Heading")) body.append("<w:b/>")
                if (p.italic) body.append("<w:i/>")
                if (p.underline) body.append("<w:u w:val=\"single\"/>")
                if (p.strike) body.append("<w:strike/>")
                if (p.style == "Heading1") body.append("<w:sz w:val=\"36\"/>")
                else if (p.style == "Heading2") body.append("<w:sz w:val=\"30\"/>")
                body.append("</w:rPr>")
            }
            val chunks = p.text.split('\n')
            for ((i, chunk) in chunks.withIndex()) {
                if (i > 0) body.append("<w:br/>")
                body.append("<w:t xml:space=\"preserve\">${OfficePackage.xmlEscape(chunk)}</w:t>")
            }
            body.append("</w:r></w:p>")
        }
        val doc = ("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>" +
            "<w:document xmlns:w=\"$W\"><w:body>$body" +
            "<w:sectPr><w:pgSz w:w=\"12240\" w:h=\"15840\"/>" +
            "<w:pgMar w:top=\"1440\" w:right=\"1440\" w:bottom=\"1440\" w:left=\"1440\"/></w:sectPr>" +
            "</w:body></w:document>").toByteArray(Charsets.UTF_8)
        val contentTypes = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>" +
            "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">" +
            "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>" +
            "<Default Extension=\"xml\" ContentType=\"application/xml\"/>" +
            "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>" +
            "</Types>"
        val rels = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>" +
            "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">" +
            "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/>" +
            "</Relationships>"
        return OfficePackage.writeZip(listOf(
            "[Content_Types].xml" to contentTypes.toByteArray(),
            "_rels/.rels" to rels.toByteArray(),
            "word/document.xml" to doc
        ))
    }
}

// ------------------------------- SHEETS ---------------------------------

internal data class CellStyle(val bold: Boolean = false, val italic: Boolean = false, val fill: Int? = null, val numberFormat: Int = 0)

internal data class SheetCell(var input: String, var style: CellStyle = CellStyle())

internal data class SheetData(
    var name: String,
    val cells: MutableMap<String, SheetCell> = HashMap()
) {
    fun copyOf(): SheetData = SheetData(name, HashMap(cells.mapValues { it.value.copy() }))
}

internal class SheetWorkbook(var sheets: MutableList<SheetData>) {

    fun rename(index: Int, title: String) {
        val previous = sheets[index].name
        val replacement = "'" + title.replace("'", "''") + "'!"
        // String constants are captured as a whole and never rewritten.
        val token = Regex(""""(?:""|[^"])*"|'(?:''|[^'])*'!|[\p{L}\p{N}_.]+!""")
        val changes = mutableListOf<Pair<SheetCell,String>>()
        for (sheet in sheets) for (cell in sheet.cells.values) {
            if (!cell.input.startsWith("=") || '!' !in cell.input) continue
            val updated = token.replace(cell.input) { match ->
                val value = match.value
                if (value.endsWith('!') && value.dropLast(1).removeSurrounding("'")
                        .replace("''", "'").equals(previous,true)) replacement else value
            }
            require(updated.length <= 8192) { "Renaming would make a formula too long" }
            if (updated != cell.input) changes.add(cell to updated)
        }
        changes.forEach { (cell, input) -> cell.input = input }
        sheets[index].name = title
        invalidate()
    }
    internal val cache = HashMap<String, EvalValue>()
    fun invalidate() = cache.clear()
    fun sheet(name: String): SheetData? = sheets.firstOrNull { it.name.equals(name, true) }
}

internal sealed interface EvalValue {
    data class Num(val value: Double) : EvalValue
    data class Text(val value: String) : EvalValue
    data class Bool(val value: Boolean) : EvalValue
    data object Empty : EvalValue
    data class Err(val code: String) : EvalValue
}

internal object SheetRefs {
    private val cellRegex = Regex("^\\$?([A-Za-z]{1,3})\\$?([0-9]{1,7})$")
    private val refRegex = Regex("^\\$?([A-Za-z]{1,3})\\$?([0-9]{1,7})$")

    fun colIndex(letters: String): Int {
        var n = 0
        for (ch in letters.uppercase()) n = n * 26 + (ch - 'A' + 1)
        require(n in 1..16384) { "Column out of range" }
        return n
    }

    fun colName(index: Int): String {
        var n = index.coerceAtLeast(1)
        val sb = StringBuilder()
        while (n > 0) {
            val rem = (n - 1) % 26
            sb.append(('A'.code + rem).toChar())
            n = (n - 1) / 26
        }
        return sb.reverse().toString()
    }

    fun parse(ref: String): Pair<Int, Int>? {
        val m = cellRegex.matchEntire(ref.trim()) ?: return null
        val col = runCatching { colIndex(m.groupValues[1]) }.getOrNull() ?: return null
        val row = m.groupValues[2].toIntOrNull()?.takeIf { it in 1..1_048_576 } ?: return null
        return col to row
    }

    fun normalize(ref: String): String? = parse(ref)?.let { (c, r) -> colName(c) + r }

    fun rangeCells(from: String, to: String, max: Int = 100_000): List<String> {
        val a = parse(from) ?: return emptyList()
        val b = parse(to) ?: return emptyList()
        val c0 = minOf(a.first, b.first); val c1 = maxOf(a.first, b.first)
        val r0 = minOf(a.second, b.second); val r1 = maxOf(a.second, b.second)
        require((r1-r0+1).toLong() * (c1-c0+1) <= max) { "Range exceeds supported size" }
        val out = ArrayList<String>()
        for (r in r0..r1) for (c in c0..c1) {
            out.add(colName(c) + r)
            if (out.size >= max) return out
        }
        return out
    }
}

internal class FormulaEvaluator(private val workbook: SheetWorkbook) {
    private val active = HashSet<String>()

    fun evaluateSheet(sheet: SheetData, ref: String): EvalValue =
        evaluate(sheet, ref.uppercase(Locale.US))

    private fun evaluate(sheet: SheetData, ref: String): EvalValue {
        val key = "${sheet.name.uppercase(Locale.US)}!$ref"
        workbook.cache[key]?.let { return it }
        val cell = sheet.cells[ref] ?: return EvalValue.Empty
        val input = cell.input
        if (input.startsWith("'")) return EvalValue.Text(input.drop(1))
        if (!input.startsWith("=")) return literal(input)
        if (active.size >= 64 || input.length > 8192) return EvalValue.Err("#LIMIT!")
        if (!active.add(key)) return EvalValue.Err("#CYCLE!")
        // Mark cycle participation in the global cache so later lookups stay bounded.
        val result = try {
            val parsed = Parser(input.substring(1), sheet).parse()
            parsed
        } catch (e: FormulaError) {
            EvalValue.Err(e.code)
        } catch (_: Exception) {
            EvalValue.Err("#ERROR!")
        } finally {
            active.remove(key)
        }
        workbook.cache[key] = result
        return result
    }

    private fun literal(raw: String): EvalValue {
        if (raw.isEmpty()) return EvalValue.Empty
        val d = raw.trim().toDoubleOrNull()
        if (d != null && d.isFinite()) return EvalValue.Num(d)
        if (raw.equals("TRUE", true)) return EvalValue.Bool(true)
        if (raw.equals("FALSE", true)) return EvalValue.Bool(false)
        return EvalValue.Text(raw)
    }

    fun formatted(sheet: SheetData, ref: String): String {
        val number = (evaluateSheet(sheet, ref) as? EvalValue.Num)?.value ?: return display(sheet, ref)
        return when (sheet.cells[ref]?.style?.numberFormat) {
            1 -> "%.0f".format(Locale.US, number)
            2 -> "%.2f".format(Locale.US, number)
            3 -> "%,.0f".format(Locale.US, number)
            4 -> "%,.2f".format(Locale.US, number)
            9 -> "%.0f%%".format(Locale.US, number * 100)
            10 -> "%.2f%%".format(Locale.US, number * 100)
            14 -> {
                val day = kotlin.math.floor(number).toLong()
                when {
                    day == 60L -> "1900-02-29"
                    day in 1..2958465 -> java.time.LocalDate.of(1899, 12, 31)
                        .plusDays(if (day < 60) day else day - 1).toString()
                    else -> display(sheet, ref)
                }
            }
            else -> display(sheet, ref)
        }
    }

    fun display(sheet: SheetData, ref: String): String {
        return when (val v = evaluateSheet(sheet, ref)) {
            is EvalValue.Num -> if (v.value == v.value.toLong().toDouble()) v.value.toLong().toString()
                else v.value.toString()
            is EvalValue.Text -> v.value
            is EvalValue.Bool -> if (v.value) "TRUE" else "FALSE"
            is EvalValue.Err -> v.code
            EvalValue.Empty -> ""
        }
    }

    private class FormulaError(val code: String) : Exception(code)

    private inner class Parser(private val src: String, private val sheet: SheetData) {
        private var pos = 0

        fun parse(): EvalValue {
            val v = parseCompare()
            skipWs()
            if (pos < src.length) throw FormulaError("#ERROR!")
            return v
        }

        private fun skipWs() { while (pos < src.length && src[pos].isWhitespace()) pos++ }
        private fun peek(): Char? { skipWs(); return src.getOrNull(pos) }
        private fun consume(ch: Char): Boolean {
            skipWs()
            if (src.getOrNull(pos) == ch) { pos++; return true }
            return false
        }
        private fun parseCompare(): EvalValue {
            var left = parseAdd()
            while (true) {
                skipWs()
                val op = when {
                    src.startsWith("<=", pos) -> "<=".also { pos += 2 }
                    src.startsWith(">=", pos) -> ">=".also { pos += 2 }
                    src.startsWith("<>", pos) -> "<>".also { pos += 2 }
                    src.getOrNull(pos) == '=' -> "=".also { pos++ }
                    src.getOrNull(pos) == '<' -> "<".also { pos++ }
                    src.getOrNull(pos) == '>' -> ">".also { pos++ }
                    else -> break
                }
                val right = parseAdd()
                left = EvalValue.Bool(compare(left, right, op))
            }
            return left
        }
        private fun parseAdd(): EvalValue {
            var left = parseMul()
            while (true) {
                when (peek()) {
                    '+' -> { pos++; left = numBinary(left, parseMul()) { a, b -> a + b } }
                    '-' -> { pos++; left = numBinary(left, parseMul()) { a, b -> a - b } }
                    else -> return left
                }
            }
        }
        private fun parseMul(): EvalValue {
            var left = parsePow()
            while (true) {
                when (peek()) {
                    '*' -> { pos++; left = numBinary(left, parsePow()) { a, b -> a * b } }
                    '/' -> {
                        pos++
                        val right = parsePow()
                        val b = num(right)
                        left = if (b == 0.0) EvalValue.Err("#DIV/0!") else numBinary(left, right) { a, b2 -> a / b2 }
                    }
                    else -> return left
                }
            }
        }
        private fun parsePow(): EvalValue {
            var left = parseUnary()
            if (peek() == '^') {
                pos++
                val right = parsePow()
                left = numBinary(left, right) { a, b -> a.pow(b) }
            }
            return left
        }
        private fun parseUnary(): EvalValue {
            return when (peek()) {
                '-' -> { pos++; numBinary(EvalValue.Num(-1.0), parseUnary()) { a, b -> a * b } }
                '+' -> { pos++; parseUnary() }
                else -> parsePercent()
            }
        }
        private fun parsePercent(): EvalValue {
            var v = parsePrimary()
            while (peek() == '%') {
                pos++
                v = numBinary(v, EvalValue.Num(.01)) { a, b -> a * b }
            }
            return v
        }
        private fun parsePrimary(): EvalValue {
            skipWs()
            val c = src.getOrNull(pos) ?: throw FormulaError("#ERROR!")
            if (c == '"') {
                pos++
                val sb = StringBuilder()
                while (pos < src.length) {
                    if (src[pos] == '"' && src.getOrNull(pos + 1) != '"') break
                    if (src[pos] == '"' && src.getOrNull(pos + 1) == '"') { sb.append('"'); pos += 2 }
                    else sb.append(src[pos++])
                }
                if (pos >= src.length) throw FormulaError("#ERROR!")
                pos++
                return EvalValue.Text(sb.toString())
            }
            if (c == '(') {
                pos++
                val v = parseCompare()
                if (!consume(')')) throw FormulaError("#ERROR!")
                return v
            }
            if (c.isDigit() || c == '.') {
                val start = pos
                while (pos < src.length && (src[pos].isDigit() || src[pos] == '.' || src[pos] == 'e' || src[pos] == 'E' ||
                        ((src[pos] == '+' || src[pos] == '-') && pos > start && (src[pos - 1] == 'e' || src[pos - 1] == 'E')))) pos++
                val raw = src.substring(start, pos)
                val d = raw.toDoubleOrNull()
                return if (d != null && d.isFinite()) EvalValue.Num(d) else EvalValue.Err("#VALUE!")
            }
            if (c == '\'') {
                pos++
                val title = StringBuilder()
                while (true) {
                    val ch = src.getOrNull(pos++) ?: throw FormulaError("#REF!")
                    if (ch != '\'') title.append(ch)
                    else if (src.getOrNull(pos) == '\'') { title.append(ch); pos++ }
                    else break
                }
                if (!consume('!')) throw FormulaError("#REF!")
                val ref = readRefToken()?.let(SheetRefs::normalize) ?: throw FormulaError("#REF!")
                return reference(title.toString(), ref)
            }
            if (c.isLetter() || c == '_' || c == '$') {
                val start = pos
                while (pos < src.length && (src[pos].isLetterOrDigit() || src[pos] == '_' || src[pos] == '.' || src[pos] == '$' || src[pos] == '!')) pos++
                var name = src.substring(start, pos)
                skipWs()
                if (src.getOrNull(pos) == '(') {
                    pos++
                    return callFunction(name.uppercase(Locale.US))
                }
                // Sheet-qualified reference may contain quoted sheet names.
                if (name.endsWith("!")) {
                    val refStart = pos
                    while (pos < src.length && (src[pos].isLetterOrDigit() || src[pos] == '$')) pos++
                    name += src.substring(refStart, pos)
                }
                if (name.equals("TRUE", true)) return EvalValue.Bool(true)
                if (name.equals("FALSE", true)) return EvalValue.Bool(false)
                val bang = name.indexOf('!')
                val sheetName = if (bang > 0) name.substring(0, bang).trim('\'') else sheet.name
                val ref = (if (bang > 0) name.substring(bang + 1) else name).replace("$", "").uppercase(Locale.US)
                val normalized = SheetRefs.normalize(ref) ?: throw FormulaError("#NAME?")
                return reference(sheetName,normalized)
            }
            throw FormulaError("#ERROR!")
        }

        private fun reference(name: String, ref: String): EvalValue {
            val target = workbook.sheet(name) ?: throw FormulaError("#REF!")
            if (!consume(':')) return evaluate(target, ref)
            val end = readRefToken()?.let(SheetRefs::normalize) ?: throw FormulaError("#REF!")
            val cells = SheetRefs.rangeCells(ref,end)
            return EvalValue.Text("__RANGE__:" + name + "{" + cells.joinToString(",") + "}")
        }

        private fun readRefToken(): String? {
            skipWs()
            val start = pos
            while (pos < src.length && (src[pos].isLetterOrDigit() || src[pos] == '$')) pos++
            if (start == pos) return null
            return src.substring(start, pos).replace("$", "").uppercase(Locale.US)
        }

        private fun callFunction(name: String): EvalValue {
            val args = ArrayList<EvalValue>()
            skipWs()
            if (peek() == ')') { pos++; } else {
                while (true) {
                    val e = parseCompare()
                    args.add(e)
                    if (consume(',')) continue
                    if (consume(')')) break
                    throw FormulaError("#ERROR!")
                }
            }
            // Ranges are represented as sentinel text by primary; expand when consumed by aggregate functions.
            fun expanded(): List<EvalValue> {
                val out = ArrayList<EvalValue>()
                for (a in args) {
                    if (a is EvalValue.Text && a.value.startsWith("__RANGE__:")) {
                        val body = a.value.removePrefix("__RANGE__:")
                        val brace = body.lastIndexOf('{')
                        if (brace > 0 && body.endsWith("}")) {
                            val target = workbook.sheet(body.substring(0, brace))
                            if (target != null) {
                                val refs = body.substring(brace + 1, body.length - 1).split(',')
                                for (ref in refs) if (ref.isNotEmpty()) out.add(evaluate(target, ref))
                            }
                        }
                    } else out.add(a)
                }
                return out
            }
            fun numbers(): List<Double> = expanded().mapNotNull { v ->
                when (v) {
                    is EvalValue.Num -> v.value
                    is EvalValue.Bool -> if (v.value) 1.0 else 0.0
                    is EvalValue.Text -> v.value.toDoubleOrNull()
                    is EvalValue.Err -> throw FormulaError(v.code)
                    else -> null
                }
            }
            return when (name) {
                "SUM" -> EvalValue.Num(numbers().sum())
                "AVERAGE", "AVG" -> numbers().let { if (it.isEmpty()) EvalValue.Err("#DIV/0!") else EvalValue.Num(it.average()) }
                "MIN" -> numbers().minOrNull()?.let { EvalValue.Num(it) } ?: EvalValue.Num(0.0)
                "MAX" -> numbers().maxOrNull()?.let { EvalValue.Num(it) } ?: EvalValue.Num(0.0)
                "COUNT" -> EvalValue.Num(expanded().count { it is EvalValue.Num || (it is EvalValue.Text && it.value.toDoubleOrNull() != null) }.toDouble())
                "COUNTA" -> EvalValue.Num(expanded().count { it !is EvalValue.Empty }.toDouble())
                "ABS" -> EvalValue.Num(abs(num(args.getOrNull(0) ?: EvalValue.Empty)))
                "SQRT" -> num(args.getOrNull(0) ?: EvalValue.Empty).let { if (it < 0) EvalValue.Err("#NUM!") else EvalValue.Num(sqrt(it)) }
                "ROUND" -> {
                    val v = num(args.getOrNull(0) ?: EvalValue.Empty)
                    val digits = num(args.getOrNull(1) ?: EvalValue.Num(0.0)).toInt().coerceIn(-12, 12)
                    val factor = 10.0.pow(digits)
                    EvalValue.Num(kotlin.math.round(v * factor) / factor)
                }
                "POWER" -> numBinary(args.getOrNull(0) ?: EvalValue.Empty, args.getOrNull(1) ?: EvalValue.Empty) { a, b -> a.pow(b) }
                "PI" -> EvalValue.Num(kotlin.math.PI)
                "EXP" -> EvalValue.Num(kotlin.math.exp(num(args.getOrNull(0) ?: EvalValue.Empty)))
                "LN" -> num(args.getOrNull(0) ?: EvalValue.Empty).let { if (it <= 0) EvalValue.Err("#NUM!") else EvalValue.Num(kotlin.math.ln(it)) }
                "LOG10" -> num(args.getOrNull(0) ?: EvalValue.Empty).let { if (it <= 0) EvalValue.Err("#NUM!") else EvalValue.Num(kotlin.math.log10(it)) }
                "SIGN" -> num(args.getOrNull(0) ?: EvalValue.Empty).let { EvalValue.Num(when { it > 0 -> 1.0; it < 0 -> -1.0; else -> 0.0 }) }
                "TRUNC" -> EvalValue.Num(kotlin.math.truncate(num(args.getOrNull(0) ?: EvalValue.Empty)))
                "CEILING" -> EvalValue.Num(kotlin.math.ceil(num(args.getOrNull(0) ?: EvalValue.Empty)))
                "FLOOR" -> EvalValue.Num(kotlin.math.floor(num(args.getOrNull(0) ?: EvalValue.Empty)))
                "ROUNDUP", "ROUNDDOWN" -> {
                    val v = num(args.getOrNull(0) ?: EvalValue.Empty)
                    val digits = num(args.getOrNull(1) ?: EvalValue.Num(0.0)).toInt().coerceIn(-12, 12)
                    val factor = 10.0.pow(digits)
                    val scaled = v * factor
                    val out = if (name == "ROUNDUP") kotlin.math.sign(scaled) * kotlin.math.ceil(kotlin.math.abs(scaled) - 1e-12) else kotlin.math.truncate(scaled)
                    EvalValue.Num(out / factor)
                }
                "SIN" -> EvalValue.Num(kotlin.math.sin(num(args.getOrNull(0) ?: EvalValue.Empty)))
                "COS" -> EvalValue.Num(kotlin.math.cos(num(args.getOrNull(0) ?: EvalValue.Empty)))
                "TAN" -> EvalValue.Num(kotlin.math.tan(num(args.getOrNull(0) ?: EvalValue.Empty)))
                "ASIN" -> num(args.getOrNull(0) ?: EvalValue.Empty).let { if (kotlin.math.abs(it) > 1) EvalValue.Err("#NUM!") else EvalValue.Num(kotlin.math.asin(it)) }
                "ACOS" -> num(args.getOrNull(0) ?: EvalValue.Empty).let { if (kotlin.math.abs(it) > 1) EvalValue.Err("#NUM!") else EvalValue.Num(kotlin.math.acos(it)) }
                "ATAN" -> EvalValue.Num(kotlin.math.atan(num(args.getOrNull(0) ?: EvalValue.Empty)))
                "RADIANS" -> EvalValue.Num(num(args.getOrNull(0) ?: EvalValue.Empty) * kotlin.math.PI / 180.0)
                "DEGREES" -> EvalValue.Num(num(args.getOrNull(0) ?: EvalValue.Empty) * 180.0 / kotlin.math.PI)
                "LEN" -> EvalValue.Num(text(args.getOrNull(0) ?: EvalValue.Empty).length.toDouble())
                "UPPER" -> EvalValue.Text(text(args.getOrNull(0) ?: EvalValue.Empty).uppercase())
                "LOWER" -> EvalValue.Text(text(args.getOrNull(0) ?: EvalValue.Empty).lowercase())
                "TRIM" -> EvalValue.Text(text(args.getOrNull(0) ?: EvalValue.Empty).trim())
                "LEFT" -> {
                    val s = text(args.getOrNull(0) ?: EvalValue.Empty)
                    val n = num(args.getOrNull(1) ?: EvalValue.Num(1.0)).toInt().coerceIn(0, s.length)
                    EvalValue.Text(s.take(n))
                }
                "RIGHT" -> {
                    val s = text(args.getOrNull(0) ?: EvalValue.Empty)
                    val n = num(args.getOrNull(1) ?: EvalValue.Num(1.0)).toInt().coerceIn(0, s.length)
                    EvalValue.Text(s.takeLast(n))
                }
                "MID" -> {
                    val s = text(args.getOrNull(0) ?: EvalValue.Empty)
                    val start = (num(args.getOrNull(1) ?: EvalValue.Num(1.0)).toInt() - 1).coerceIn(0, s.length)
                    val len = num(args.getOrNull(2) ?: EvalValue.Num(0.0)).toInt().coerceIn(0, s.length - start)
                    EvalValue.Text(s.substring(start, start + len))
                }
                "EXACT" -> EvalValue.Bool(text(args.getOrNull(0) ?: EvalValue.Empty) == text(args.getOrNull(1) ?: EvalValue.Empty))
                "VALUE" -> EvalValue.Num(num(args.getOrNull(0) ?: EvalValue.Empty))
                "SUBSTITUTE" -> {
                    val s = text(args.getOrNull(0) ?: EvalValue.Empty)
                    val old = text(args.getOrNull(1) ?: EvalValue.Empty)
                    val rep = text(args.getOrNull(2) ?: EvalValue.Empty)
                    EvalValue.Text(if (old.isEmpty()) s else s.replace(old, rep))
                }
                "FIND" -> {
                    val needle = text(args.getOrNull(0) ?: EvalValue.Empty)
                    val hay = text(args.getOrNull(1) ?: EvalValue.Empty)
                    val idx = hay.indexOf(needle)
                    if (idx < 0) EvalValue.Err("#VALUE!") else EvalValue.Num((idx + 1).toDouble())
                }
                "CONCAT", "CONCATENATE" -> EvalValue.Text(expanded().joinToString("") { text(it) })
                "IFERROR" -> {
                    val first = args.getOrNull(0) ?: EvalValue.Empty
                    if (first is EvalValue.Err) args.getOrNull(1) ?: EvalValue.Empty else first
                }
                "ISERROR" -> EvalValue.Bool(args.getOrNull(0) is EvalValue.Err)
                "ISBLANK" -> EvalValue.Bool((args.getOrNull(0) ?: EvalValue.Empty) is EvalValue.Empty)
                "ISNUMBER" -> EvalValue.Bool(args.getOrNull(0) is EvalValue.Num)
                "ISTEXT" -> EvalValue.Bool(args.getOrNull(0) is EvalValue.Text)
                "CHOOSE" -> {
                    val pick = num(args.getOrNull(0) ?: EvalValue.Empty).toInt()
                    args.getOrNull(pick) ?: EvalValue.Err("#VALUE!")
                }
                "COUNTIF", "SUMIF", "AVERAGEIF" -> {
                    val rangeArg = args.getOrNull(0) as? EvalValue.Text ?: return EvalValue.Err("#ERROR!")
                    val crit = text(args.getOrNull(1) ?: EvalValue.Empty)
                    val body = rangeArg.value.removePrefix("__RANGE__:")
                    val brace = body.lastIndexOf('{')
                    val target = if (brace > 0 && body.endsWith("}")) workbook.sheet(body.substring(0, brace)) else null
                    val refs = if (target != null) body.substring(brace + 1, body.length - 1).split(',').filter { it.isNotEmpty() } else emptyList()
                    val sumArg = (args.getOrNull(2) as? EvalValue.Text)?.value?.removePrefix("__RANGE__:")
                    val sBrace = sumArg?.lastIndexOf('{') ?: -1
                    val sTarget = if (sumArg != null && sBrace > 0 && sumArg.endsWith("}")) workbook.sheet(sumArg.substring(0, sBrace)) else target
                    val sRefs = if (sumArg != null && sBrace > 0 && sumArg.endsWith("}")) sumArg.substring(sBrace + 1, sumArg.length - 1).split(',').filter { it.isNotEmpty() } else refs
                    val op = when {
                        crit.startsWith("<=") -> "<="; crit.startsWith(">=") -> ">="; crit.startsWith("<>") -> "<>"
                        crit.startsWith("<") -> "<"; crit.startsWith(">") -> ">"; crit.startsWith("=") -> "="; else -> "="
                    }
                    val rhs = crit.removePrefix(op)
                    var count = 0; var sum = 0.0
                    for (i in refs.indices) {
                        val cv = target?.let { evaluate(it, refs[i]) } ?: continue
                        val matched = compare(cv, EvalValue.Text(rhs), op)
                        if (matched) {
                            count++
                            val tv = sRefs.getOrNull(i)?.let { sr -> sTarget?.let { evaluate(it, sr) } }
                            when (tv) {
                                is EvalValue.Num -> sum += tv.value
                                is EvalValue.Text -> tv.value.toDoubleOrNull()?.let { sum += it }
                                else -> {}
                            }
                        }
                    }
                    when (name) {
                        "COUNTIF" -> EvalValue.Num(count.toDouble())
                        "SUMIF" -> EvalValue.Num(sum)
                        else -> if (count == 0) EvalValue.Err("#DIV/0!") else EvalValue.Num(sum / count)
                    }
                }
                "MATCH" -> {
                    val needle = text(args.getOrNull(0) ?: EvalValue.Empty)
                    val rangeArg = args.getOrNull(1) as? EvalValue.Text ?: return EvalValue.Err("#ERROR!")
                    val body = rangeArg.value.removePrefix("__RANGE__:")
                    val brace = body.lastIndexOf('{')
                    val target = if (brace > 0 && body.endsWith("}")) workbook.sheet(body.substring(0, brace)) else return EvalValue.Err("#REF!")
                    val refs = body.substring(brace + 1, body.length - 1).split(',').filter { it.isNotEmpty() }
                    val idx = refs.indexOfFirst { target?.let { t -> text(evaluate(t, it)).equals(needle, true) } == true }
                    if (idx < 0) EvalValue.Err("#N/A") else EvalValue.Num((idx + 1).toDouble())
                }
                "INDEX" -> {
                    val rangeArg = args.getOrNull(0) as? EvalValue.Text ?: return EvalValue.Err("#ERROR!")
                    val r = num(args.getOrNull(1) ?: EvalValue.Num(1.0)).toInt()
                    val body = rangeArg.value.removePrefix("__RANGE__:")
                    val brace = body.lastIndexOf('{')
                    val target = if (brace > 0 && body.endsWith("}")) workbook.sheet(body.substring(0, brace)) else return EvalValue.Err("#REF!")
                    val refs = body.substring(brace + 1, body.length - 1).split(',').filter { it.isNotEmpty() }
                    val ref = refs.getOrNull(r - 1) ?: return EvalValue.Err("#REF!")
                    target?.let { evaluate(it, ref) } ?: EvalValue.Err("#REF!")
                }
                "TODAY" -> {
                    val cal = java.util.Calendar.getInstance()
                    val epoch = java.util.Calendar.getInstance().apply { set(1899, 11, 30, 0, 0, 0); set(java.util.Calendar.MILLISECOND, 0) }
                    EvalValue.Num(((cal.timeInMillis - epoch.timeInMillis) / 86_400_000L).toDouble())
                }
                "DATE" -> {
                    val y = num(args.getOrNull(0) ?: EvalValue.Empty).toInt()
                    val m = num(args.getOrNull(1) ?: EvalValue.Empty).toInt()
                    val d = num(args.getOrNull(2) ?: EvalValue.Empty).toInt()
                    val cal = java.util.Calendar.getInstance().apply { set(y, m - 1, d, 0, 0, 0); set(java.util.Calendar.MILLISECOND, 0) }
                    val epoch = java.util.Calendar.getInstance().apply { set(1899, 11, 30, 0, 0, 0); set(java.util.Calendar.MILLISECOND, 0) }
                    EvalValue.Num(((cal.timeInMillis - epoch.timeInMillis) / 86_400_000L).toDouble())
                }
                "YEAR", "MONTH", "DAY" -> {
                    val serial = num(args.getOrNull(0) ?: EvalValue.Empty).toLong()
                    val cal = java.util.Calendar.getInstance().apply { set(1899, 11, 30, 0, 0, 0); set(java.util.Calendar.MILLISECOND, 0); add(java.util.Calendar.DAY_OF_YEAR, serial.toInt()) }
                    EvalValue.Num(when (name) {
                        "YEAR" -> cal.get(java.util.Calendar.YEAR).toDouble()
                        "MONTH" -> (cal.get(java.util.Calendar.MONTH) + 1).toDouble()
                        else -> cal.get(java.util.Calendar.DAY_OF_MONTH).toDouble()
                    })
                }
                "IF" -> {
                    val cond = truthy(args.getOrNull(0) ?: EvalValue.Empty)
                    args.getOrNull(if (cond) 1 else 2) ?: EvalValue.Empty
                }
                "AND" -> EvalValue.Bool(expanded().all { truthy(it) })
                "OR" -> EvalValue.Bool(expanded().any { truthy(it) })
                "NOT" -> EvalValue.Bool(!truthy(args.getOrNull(0) ?: EvalValue.Empty))
                else -> throw FormulaError("#NAME?")
            }
        }

        private fun num(v: EvalValue): Double = when (v) {
            is EvalValue.Num -> v.value
            is EvalValue.Bool -> if (v.value) 1.0 else 0.0
            is EvalValue.Text -> v.value.trim().toDoubleOrNull() ?: throw FormulaError("#VALUE!")
            EvalValue.Empty -> 0.0
            is EvalValue.Err -> throw FormulaError(v.code)
        }

        private fun text(v: EvalValue): String = when (v) {
            is EvalValue.Num -> if (v.value == v.value.toLong().toDouble()) v.value.toLong().toString() else v.value.toString()
            is EvalValue.Text -> v.value
            is EvalValue.Bool -> if (v.value) "TRUE" else "FALSE"
            is EvalValue.Err -> v.code
            EvalValue.Empty -> ""
        }

        private fun truthy(v: EvalValue): Boolean = when (v) {
            is EvalValue.Bool -> v.value
            is EvalValue.Num -> v.value != 0.0
            is EvalValue.Text -> v.value.equals("TRUE", true) || (v.value.toDoubleOrNull()?.let { it != 0.0 } ?: v.value.isNotEmpty())
            is EvalValue.Err -> false
            EvalValue.Empty -> false
        }

        private fun numBinary(a: EvalValue, b: EvalValue, op: (Double, Double) -> Double): EvalValue {
            if (a is EvalValue.Err) return a
            if (b is EvalValue.Err) return b
            return try {
                val result = op(num(a), num(b))
                if (result.isFinite()) EvalValue.Num(result) else EvalValue.Err("#NUM!")
            } catch (e: FormulaError) { EvalValue.Err(e.code) }
        }

        private fun compare(a: EvalValue, b: EvalValue, op: String): Boolean {
            val na = (a as? EvalValue.Num)?.value ?: (a as? EvalValue.Text)?.value?.toDoubleOrNull()
            val nb = (b as? EvalValue.Num)?.value ?: (b as? EvalValue.Text)?.value?.toDoubleOrNull()
            val cmp = if (na != null && nb != null) na.compareTo(nb) else text(a).compareTo(text(b))
            return when (op) {
                "=" -> cmp == 0; "<>" -> cmp != 0; "<" -> cmp < 0; ">" -> cmp > 0
                "<=" -> cmp <= 0; ">=" -> cmp >= 0; else -> false
            }
        }
    }
}

internal object SheetEngine {
    fun parseXlsx(bytes: ByteArray): Pair<SheetWorkbook, List<String>> {
        val parts = OfficePackage.readZip(bytes)
        val warnings = ArrayList<String>()
        if ("mimetype" in parts && "content.xml" in parts) return OpenDocument.workbook(parts)
        val shared = ArrayList<String>()
        parts["xl/sharedStrings.xml"]?.let { raw ->
            val p = OfficePackage.parser(raw)
            var current: StringBuilder? = null
            var inSi = false
            while (true) {
                val ev = p.next()
                if (ev == XmlPullParser.END_DOCUMENT) break
                when (ev) {
                    XmlPullParser.START_TAG -> when (OfficePackage.local(p)) {
                        "si" -> { inSi = true; current = StringBuilder() }
                        "t" -> if (inSi) current?.append(p.nextText())
                    }
                    XmlPullParser.END_TAG -> if (OfficePackage.local(p) == "si") {
                        shared.add(current?.toString() ?: ""); current = null; inSi = false
                    }
                }
            }
        }
        val styles = parseStyles(parts["xl/styles.xml"], warnings)
        val rels = HashMap<String, String>()
        parts["xl/_rels/workbook.xml.rels"]?.let { raw ->
            val p = OfficePackage.parser(raw)
            while (true) {
                val ev = p.next()
                if (ev == XmlPullParser.END_DOCUMENT) break
                if (ev == XmlPullParser.START_TAG && OfficePackage.local(p) == "Relationship") {
                    val id = OfficePackage.attr(p, "Id") ?: continue
                    val target = OfficePackage.attr(p, "Target") ?: continue
                    val normalized = if (target.startsWith("/")) target.drop(1)
                        else if (target.startsWith("xl/")) target else "xl/$target"
                    rels[id] = normalized.replace("\\", "/")
                }
            }
        }
        val sheetDefs = ArrayList<Pair<String, String>>()
        val workbookXml = parts["xl/workbook.xml"] ?: error("XLSX is missing xl/workbook.xml")
        val wp = OfficePackage.parser(workbookXml)
        while (true) {
            val ev = wp.next()
            if (ev == XmlPullParser.END_DOCUMENT) break
            if (ev == XmlPullParser.START_TAG && OfficePackage.local(wp) == "sheet") {
                val name = OfficePackage.attr(wp, "name") ?: "Sheet ${sheetDefs.size + 1}"
                val rid = OfficePackage.attr(wp, "id") ?: ""
                val target = rels[rid] ?: "xl/worksheets/sheet${sheetDefs.size + 1}.xml"
                sheetDefs.add(name to target)
            }
        }
        val sheets = ArrayList<SheetData>()
        var charts = 0
        for ((name, target) in sheetDefs) {
            val sheet = SheetData(name)
            val raw = parts[target] ?: parts[target.removePrefix("xl/")] ?: error("Missing sheet: $name")
            val p = OfficePackage.parser(raw)
            var cellRef: String? = null
            var type: String? = null
            var styleIdx = 0
            var formula: String? = null
            var value: String? = null
            var inline = StringBuilder()
            var inInline = false
            var event = p.eventType
            while (event != XmlPullParser.END_DOCUMENT) {
                when (event) {
                    XmlPullParser.START_TAG -> when (OfficePackage.local(p)) {
                        "c" -> {
                            cellRef = OfficePackage.attr(p, "r"); type = OfficePackage.attr(p, "t")
                            styleIdx = OfficePackage.attr(p, "s")?.toIntOrNull() ?: 0
                            formula = null; value = null; inline = StringBuilder(); inInline = false
                        }
                        "f" -> {
                            require(OfficePackage.attr(p, "t") in listOf(null,"normal")) {
                                "Shared or array formulas require desktop editing"
                            }
                            formula = p.nextText()
                        }
                        "v" -> value = p.nextText()
                        "is" -> inInline = true
                        "t" -> if (inInline) inline.append(p.nextText())
                        "mergeCell" -> warnings.add("Merged cells displayed as top-left values")
                        "drawing", "chart" -> charts++
                    }
                    XmlPullParser.END_TAG -> when (OfficePackage.local(p)) {
                        "is" -> inInline = false
                        "c" -> {
                            val ref = cellRef?.uppercase(Locale.US)?.let { SheetRefs.normalize(it) }
                            require(ref != null) { "Missing or unsupported cell reference" }
                            run {
                                val input = when {
                                    formula != null -> "=$formula"
                                    type == "s" -> value?.toIntOrNull()?.let { shared.getOrNull(it) } ?: error("Invalid shared string")
                                    type == "inlineStr" -> inline.toString()
                                    type == "b" -> if (value == "1") "TRUE" else "FALSE"
                                    else -> value ?: ""
                                }
                                if (input.isNotEmpty() || styleIdx != 0) {
                                    val stored = if (formula == null && type in setOf("inlineStr","str","s")) "'$input" else input
                                    sheet.cells[ref] = SheetCell(stored, styles.getOrNull(styleIdx) ?: CellStyle())
                                }
                            }
                            cellRef = null; formula = null; value = null
                        }
                    }
                }
                event = p.next()
            }
            sheets.add(sheet)
        }
        if (charts > 0) warnings.add("$charts embedded chart/drawing object${if (charts == 1) "" else "s"} not edited in this mobile subset")
        if (sheets.isEmpty()) sheets.add(SheetData("Sheet1"))
        return SheetWorkbook(sheets.toMutableList()) to warnings
    }

    private fun parseStyles(raw: ByteArray?, warnings: MutableList<String>): List<CellStyle> {
        if (raw == null) return emptyList()
        val p = OfficePackage.parser(raw)
        val fonts = ArrayList<Pair<Boolean, Boolean>>()
        val fills = ArrayList<Int?>()
        val xfs = ArrayList<Triple<Int, Int, Int>>()
        var section = ""
        var bold = false; var italic = false; var fillColor: Int? = null
        var fontId = 0; var fillId = 0; var formatId = 0
        while (true) {
            val ev = p.next()
            if (ev == XmlPullParser.END_DOCUMENT) break
            when (ev) {
                XmlPullParser.START_TAG -> {
                    val tag = OfficePackage.local(p)
                    when (tag) {
                        "fonts", "fills", "cellXfs" -> section = tag
                        "font" -> if (section == "fonts") { bold = false; italic = false }
                        "fill" -> if (section == "fills") fillColor = null
                        "xf" -> if (section == "cellXfs") {
                            formatId = OfficePackage.attr(p, "numFmtId")?.toIntOrNull() ?: 0
                            if (formatId !in setOf(0,1,2,3,4,9,10,14)) {
                                val warning = "Unsupported number formats use General on mobile and in exported copies"
                                if (warning !in warnings) warnings.add(warning)
                                formatId = 0
                            }
                            fontId = OfficePackage.attr(p, "fontId")?.toIntOrNull() ?: 0
                            fillId = OfficePackage.attr(p, "fillId")?.toIntOrNull() ?: 0
                        }
                        "b" -> if (section == "fonts") bold = true
                        "i" -> if (section == "fonts") italic = true
                        "fgColor" -> if (section == "fills") {
                            val rgb = OfficePackage.attr(p, "rgb")
                            fillColor = rgb?.takeLast(6)?.toIntOrNull(16)?.or(0xff000000.toInt())
                        }
                    }
                }
                XmlPullParser.END_TAG -> when (OfficePackage.local(p)) {
                    "font" -> if (section == "fonts") fonts.add(bold to italic)
                    "fill" -> if (section == "fills") fills.add(fillColor)
                    "xf" -> if (section == "cellXfs") xfs.add(Triple(fontId, fillId, formatId))
                }
            }
        }
        return xfs.map { (f, fl, fmt) ->
            val font = fonts.getOrNull(f) ?: (false to false)
            CellStyle(font.first, font.second, fills.getOrNull(fl), fmt)
        }
    }

    fun writeXlsx(workbook: SheetWorkbook): ByteArray {
        val sheets = workbook.sheets.ifEmpty { mutableListOf(SheetData("Sheet1")) }
        require(sheets.size <= 64) { "Workbook has too many sheets" }
        val evaluator = FormulaEvaluator(workbook)
        val stylesUsed = LinkedHashMap<CellStyle, Int>()
        stylesUsed[CellStyle()] = 0
        val sheetXml = ArrayList<ByteArray>()
        for (sheet in sheets) {
            require(sheet.name.length in 1..31) { "Invalid sheet name" }
            val rows = sheet.cells.keys.map { ref ->
                val (c,r) = requireNotNull(SheetRefs.parse(ref)) { "Invalid cell address" }
                Triple(r,c,ref)
            }.sortedWith(compareBy({ it.first }, { it.second })).groupBy { it.first }
            val sb = StringBuilder("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>")
            sb.append("<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\"><sheetData>")
            for ((rowNum, cells) in rows) {
                sb.append("<row r=\"$rowNum\">")
                for ((_, col, ref) in cells) {
                    val cell = sheet.cells[ref] ?: continue
                    val styleIdx = stylesUsed.getOrPut(cell.style) {
                        require(stylesUsed.size < 4096) { "Workbook exceeds the mobile format limit" }
                        stylesUsed.size
                    }
                    val sAttr = if (styleIdx > 0) " s=\"$styleIdx\"" else ""
                    if (cell.input.startsWith("=")) {
                        val formula = cell.input.substring(1)
                        val (type, cached) = when (val result = evaluator.evaluateSheet(sheet, ref)) {
                            is EvalValue.Num -> "" to result.value.takeIf { it.isFinite() }?.toString()
                            is EvalValue.Text -> " t=\"str\"" to result.value
                            is EvalValue.Bool -> " t=\"b\"" to if (result.value) "1" else "0"
                            // Leave unsupported expressions for recalculation by the receiving application.
                            else -> "" to null
                        }
                        sb.append("<c r=\"$ref\"$sAttr$type><f>${OfficePackage.xmlEscape(formula)}</f>")
                        if (cached != null) sb.append("<v>${OfficePackage.xmlEscape(cached)}</v>")
                        sb.append("</c>")
                    } else {
                        if (cell.input.equals("TRUE",true) || cell.input.equals("FALSE",true)) {
                            val value = if (cell.input.equals("TRUE",true)) 1 else 0
                            sb.append("<c r=\"$ref\"$sAttr t=\"b\"><v>$value</v></c>")
                            continue
                        }
                        val num = cell.input.toDoubleOrNull()
                        val numeric = num != null && num.isFinite() &&
                            cell.input.trim().matches(Regex("-?(0|[1-9][0-9]*)(\\.[0-9]+)?([eE][+-]?[0-9]+)?"))
                        if (numeric) {
                            sb.append("<c r=\"$ref\"$sAttr><v>${cell.input.trim()}</v></c>")
                        } else {
                            sb.append("<c r=\"$ref\" t=\"inlineStr\"$sAttr><is><t xml:space=\"preserve\">${OfficePackage.xmlEscape(cell.input.removePrefix("'"))}</t></is></c>")
                        }
                    }
                }
                sb.append("</row>")
            }
            sb.append("</sheetData></worksheet>")
            sheetXml.add(sb.toString().toByteArray(Charsets.UTF_8))
        }
        // Styles: collect unique fonts and fills.
        val fontMap = LinkedHashMap<Pair<Boolean, Boolean>, Int>()
        val fillColors = ArrayList<Int?>()
        fillColors.add(null); fillColors.add(null)
        val fillMap = HashMap<Int, Int>()
        for (style in stylesUsed.keys) {
            fontMap.getOrPut(style.bold to style.italic) { fontMap.size }
            style.fill?.let { color -> fillMap.getOrPut(color) { fillColors.size.also { fillColors.add(color) } } }
        }
        val styles = StringBuilder("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>")
        styles.append("<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">")
        styles.append("<fonts count=\"${fontMap.size.coerceAtLeast(1)}\">")
        if (fontMap.isEmpty()) styles.append("<font><sz val=\"11\"/><name val=\"Calibri\"/></font>")
        for ((font, _) in fontMap.entries.sortedBy { it.value }) {
            styles.append("<font>")
            if (font.first) styles.append("<b/>")
            if (font.second) styles.append("<i/>")
            styles.append("<sz val=\"11\"/><name val=\"Calibri\"/></font>")
        }
        styles.append("</fonts><fills count=\"${fillColors.size}\">")
        styles.append("<fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/></fill>")
        for (i in 2 until fillColors.size) {
            val rgb = String.format(Locale.US, "FF%06X", (fillColors[i] ?: 0) and 0xffffff)
            styles.append("<fill><patternFill patternType=\"solid\"><fgColor rgb=\"$rgb\"/><bgColor indexed=\"64\"/></patternFill></fill>")
        }
        styles.append("</fills><borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders>")
        styles.append("<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>")
        styles.append("<cellXfs count=\"${stylesUsed.size}\">")
        for ((style, _) in stylesUsed.entries.sortedBy { it.value }) {
            val fontId = fontMap[style.bold to style.italic] ?: 0
            val fillId = style.fill?.let { fillMap[it] } ?: 0
            styles.append("<xf numFmtId=\"${style.numberFormat}\" fontId=\"$fontId\" fillId=\"$fillId\" borderId=\"0\" xfId=\"0\"" +
                (if (style.numberFormat != 0) " applyNumberFormat=\"1\"" else "") +
                (if (style.bold || style.italic) " applyFont=\"1\"" else "") +
                (if (fillId > 0) " applyFill=\"1\"" else "") + "/>")
        }
        styles.append("</cellXfs></styleSheet>")
        val workbookXml = StringBuilder("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>")
        workbookXml.append("<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" " +
            "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"><sheets>")
        sheets.forEachIndexed { i, s ->
            workbookXml.append("<sheet name=\"${OfficePackage.xmlEscape(s.name.take(31))}\" sheetId=\"${i + 1}\" r:id=\"rId${i + 1}\"/>")
        }
        workbookXml.append("</sheets></workbook>")
        val rels = StringBuilder("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>")
        rels.append("<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">")
        sheets.forEachIndexed { i, _ ->
            rels.append("<Relationship Id=\"rId${i + 1}\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet${i + 1}.xml\"/>")
        }
        rels.append("<Relationship Id=\"rId${sheets.size + 1}\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>")
        rels.append("</Relationships>")
        val contentTypes = StringBuilder("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>")
        contentTypes.append("<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">" +
            "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>" +
            "<Default Extension=\"xml\" ContentType=\"application/xml\"/>" +
            "<Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>" +
            "<Override PartName=\"/xl/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/>")
        sheets.forEachIndexed { i, _ ->
            contentTypes.append("<Override PartName=\"/xl/worksheets/sheet${i + 1}.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>")
        }
        contentTypes.append("</Types>")
        val rootRels = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>" +
            "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">" +
            "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"xl/workbook.xml\"/>" +
            "</Relationships>"
        val entries = ArrayList<Pair<String, ByteArray>>()
        entries.add("[Content_Types].xml" to contentTypes.toString().toByteArray())
        entries.add("_rels/.rels" to rootRels.toByteArray())
        entries.add("xl/workbook.xml" to workbookXml.toString().toByteArray())
        entries.add("xl/_rels/workbook.xml.rels" to rels.toString().toByteArray())
        entries.add("xl/styles.xml" to styles.toString().toByteArray())
        sheets.forEachIndexed { i, _ -> entries.add("xl/worksheets/sheet${i + 1}.xml" to sheetXml[i]) }
        return OfficePackage.writeZip(entries)
    }

    fun parseCsv(bytes: ByteArray): SheetData {
        val text = String(bytes, Charsets.UTF_8).removePrefix("\uFEFF")
        val rows = ArrayList<List<String>>()
        var row = ArrayList<String>()
        val cell = StringBuilder()
        var inQuotes = false
        var i = 0
        while (i < text.length) {
            val ch = text[i]
            if (inQuotes) {
                if (ch == '"') {
                    if (i + 1 < text.length && text[i + 1] == '"') { cell.append('"'); i++ }
                    else inQuotes = false
                } else cell.append(ch)
            } else when (ch) {
                '"' -> inQuotes = true
                ',' -> { row.add(cell.toString()); cell.setLength(0) }
                '\r' -> if (i + 1 < text.length && text[i + 1] == '\n') i++
                '\n' -> { row.add(cell.toString()); cell.setLength(0); rows.add(row); row = ArrayList(); if (rows.size >= 200_000) break }
                else -> cell.append(ch)
            }
            i++
        }
        if (cell.isNotEmpty() || row.isNotEmpty()) { row.add(cell.toString()); rows.add(row) }
        val sheet = SheetData("Sheet1")
        rows.forEachIndexed { r, values ->
            if (r >= 1_048_576) return@forEachIndexed
            values.forEachIndexed { c, value ->
                if (c < 16384 && value.isNotEmpty()) {
                    sheet.cells[SheetRefs.colName(c + 1) + (r + 1)] = SheetCell(if (value.startsWith("=") || value.startsWith("'")) "'$value" else value)
                }
            }
        }
        return sheet
    }

    fun writeCsv(sheet: SheetData, workbook: SheetWorkbook): ByteArray {
        val evaluator = FormulaEvaluator(workbook)
        val parsed = sheet.cells.keys.mapNotNull { ref -> SheetRefs.parse(ref)?.let { Triple(ref, it.first, it.second) } }
        if (parsed.isEmpty()) return ByteArray(0)
        val maxRow = parsed.maxOf { it.third }
        val maxCol = parsed.maxOf { it.second }
        require(maxRow.toLong()*maxCol <= 2_000_000) { "CSV rectangle too large. Export XLSX instead." }
        val sb = StringBuilder()
        for (r in 1..maxRow) {
            for (c in 1..maxCol) {
                if (c > 1) sb.append(',')
                val ref = SheetRefs.colName(c) + r
                if (sheet.cells.containsKey(ref)) {
                    val value = evaluator.display(sheet, ref)
                    if (value.contains(',') || value.contains('"') || value.contains('\n') || value.contains('\r')) {
                        sb.append('"').append(value.replace("\"", "\"\"")).append('"')
                    } else sb.append(value)
                }
            }
            sb.append("\r\n")
            if (sb.length > 32 shl 20) break
        }
        return sb.toString().toByteArray(Charsets.UTF_8)
    }
}
