package io.prism.pocket

import android.net.Uri
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts.OpenDocument
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

@Composable
internal fun DocxScreen(onBack: () -> Unit, initialUri: Uri? = null) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    var paragraphs by remember { mutableStateOf(listOf(DocParagraph(""))) }
    var filename by remember { mutableStateOf("Untitled.docx") }
    var warnings by remember { mutableStateOf(emptyList<String>()) }
    var dirty by remember { mutableStateOf(false) }
    var preview by remember { mutableStateOf(false) }
    var message by remember { mutableStateOf("") }
    var busy by remember { mutableStateOf(false) }
    var loaded by remember { mutableStateOf(false) }

    fun openUri(uri: Uri) {
        scope.launch {
            busy = true
            try {
                val name = context.contentResolver.query(uri, arrayOf(android.provider.OpenableColumns.DISPLAY_NAME),
                    null, null, null)?.use { c -> if (c.moveToFirst()) c.getString(0) else null } ?: "Document.docx"
                val (model, fileName) = withContext(Dispatchers.IO) {
                    val bytes = context.contentResolver.openInputStream(uri)?.use { DocumentImaging.readBounded(it) }
                        ?: error("File is unavailable")
                    DocxEngine.parse(bytes) to name
                }
                paragraphs = model.paragraphs.toList()
                warnings = model.warnings
                filename = fileName
                dirty = false
                message = "Opened ${paragraphs.size} paragraph${if (paragraphs.size == 1) "" else "s"}"
            } catch (e: Exception) {
                message = e.message?.take(140) ?: "Could not open this document"
            } finally { busy = false; loaded = true }
        }
    }
    val choose = rememberLauncherForActivityResult(OpenDocument()) { uri -> if (uri != null) openUri(uri) }
    LaunchedEffect(Unit) {
        if (initialUri != null) openUri(initialUri)
        else loaded = true
    }
    fun update(index: Int, block: (DocParagraph) -> DocParagraph) {
        if (index !in paragraphs.indices) return
        paragraphs = paragraphs.toMutableList().also { it[index] = block(it[index]) }
        dirty = true
    }
    fun save(kind: String) {
        if (busy) return
        scope.launch {
            busy = true
            try {
                val model = DocxModel(paragraphs.toMutableList(), filename.substringBeforeLast('.'))
                val bytes = when (kind) {
                    "odt" -> withContext(Dispatchers.IO) { OpenDocumentWriter.document(model) }
                    "docx" -> withContext(Dispatchers.IO) { DocxEngine.write(model) }
                    "txt" -> paragraphs.joinToString("\n\n") { p ->
                        (if (p.list) "• " else "") + p.text
                    }.toByteArray(Charsets.UTF_8)
                    else -> withContext(Dispatchers.IO) { DocxEngine.write(model) }
                }
                if (kind == "share") {
                    val outName = safeFileName(filename.substringBeforeLast('.') + ".docx", "PRISM.docx")
                    val uri = withContext(Dispatchers.IO) { shareBytes(context, bytes, outName,
                        "application/vnd.openxmlformats-officedocument.wordprocessingml.document") }
                    launchShare(context, uri,
                        "application/vnd.openxmlformats-officedocument.wordprocessingml.document", "Share document")
                } else {
                    val outName = when (kind) {
                        "odt" -> safeFileName(filename.substringBeforeLast('.') + ".odt")
                        "txt" -> safeFileName(filename.substringBeforeLast('.') + ".txt")
                        else -> safeFileName(filename.substringBeforeLast('.') + ".docx")
                    }
                    val mime = if (kind == "odt") "application/vnd.oasis.opendocument.text" else if (kind == "txt") "text/plain" else
                        "application/vnd.openxmlformats-officedocument.wordprocessingml.document"
                    withContext(Dispatchers.IO) { saveToDownloads(context, bytes, outName, mime) }
                    if (kind == "docx" && paragraphs == model.paragraphs) dirty = false
                    message = "Saved $outName to ${destinationLabel()}"
                }
            } catch (e: Exception) { message = e.message?.take(140) ?: "Save failed" }
            finally { busy = false }
        }
    }
    val guard = rememberEditGuard(dirty, busy)
    BackHandler { guard(onBack) }
    ToolScreen("Docs", "$filename${if (dirty) " · edited" else ""}", { guard(onBack) }, actions = {
        if (busy) CircularProgressIndicator(Modifier.size(22.dp), strokeWidth = 2.dp)
        TextButton(onClick = { preview = !preview }) { Text(if (preview) "Edit" else "Preview") }
        TextButton(onClick = { guard { paragraphs = listOf(DocParagraph("")); filename = "Untitled.docx"; dirty = false; warnings = emptyList(); message = "" } }) { Text("New") }
        TextButton(onClick = { guard { choose.launch(arrayOf("*/*")) } }) { Text("Open") }
    }) {
        MessageBanner(message) { message = "" }
        warnings.forEach { warning ->
            Surface(color = MaterialTheme.colorScheme.primary.copy(alpha = .12f), shape = RoundedCornerShape(12.dp),
                modifier = Modifier.fillMaxWidth().padding(horizontal = 12.dp, vertical = 2.dp)) {
                Text("Import note · $warning", Modifier.padding(8.dp), style = MaterialTheme.typography.labelSmall)
            }
        }
        ChipRow {
            ActionButton("Save DOCX", primary = true, enabled = !busy) { save("docx") }
            ActionButton("ODT · text and headings", enabled = !busy) { save("odt") }
            ActionButton("Save text", enabled = !busy) { save("txt") }
            ActionButton("Share", enabled = !busy) { save("share") }
            ActionButton("+ Paragraph") {
                paragraphs = paragraphs + DocParagraph("")
                dirty = true
            }
        }
        if (preview) {
            Column(Modifier.fillMaxWidth().weight(1f).verticalScroll(rememberScrollState()).padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp)) {
                if (filename.isNotBlank()) Text(filename, style = MaterialTheme.typography.labelMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant)
                paragraphs.forEach { p ->
                    val size = when (p.style) { "Heading1", "Title" -> 26.sp; "Heading2" -> 21.sp; "Heading3" -> 17.sp; else -> 15.sp }
                    val align = when (p.alignment) { "center" -> TextAlign.Center; "right" -> TextAlign.End; "justify" -> TextAlign.Justify; else -> TextAlign.Start }
                    val deco = when {
                        p.underline && p.strike -> androidx.compose.ui.text.style.TextDecoration.combine(
                            listOf(androidx.compose.ui.text.style.TextDecoration.Underline, androidx.compose.ui.text.style.TextDecoration.LineThrough))
                        p.underline -> androidx.compose.ui.text.style.TextDecoration.Underline
                        p.strike -> androidx.compose.ui.text.style.TextDecoration.LineThrough
                        else -> androidx.compose.ui.text.style.TextDecoration.None
                    }
                    Text((if (p.list) "• " else "") + p.text.ifEmpty { " " }, fontSize = size,
                        fontWeight = if (p.bold || p.style.startsWith("Heading")) FontWeight.Bold else FontWeight.Normal,
                        fontStyle = if (p.italic) FontStyle.Italic else FontStyle.Normal,
                        textDecoration = deco,
                        textAlign = align, modifier = Modifier.fillMaxWidth())
                }
            }
        } else {
            if (paragraphs.size > 400) {
                Text("Editing first 400 paragraphs · split large documents for full editing",
                    Modifier.padding(horizontal = 12.dp), style = MaterialTheme.typography.labelSmall)
            }
            LazyColumn(Modifier.fillMaxWidth().weight(1f).padding(horizontal = 12.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp),
                contentPadding = PaddingValues(vertical = 6.dp)) {
                itemsIndexed(paragraphs.take(400)) { index, p ->
                    GlassCard(Modifier.fillMaxWidth(), padding = 10) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text("¶ ${index + 1}", style = MaterialTheme.typography.labelSmall,
                                color = MaterialTheme.colorScheme.primary, modifier = Modifier.width(42.dp))
                            Text(if (p.style == "Normal") "Text" else p.style, style = MaterialTheme.typography.labelMedium,
                                modifier = Modifier.weight(1f), maxLines = 1, overflow = TextOverflow.Ellipsis)
                            TextButton(onClick = {
                                val order = listOf("Normal", "Heading1", "Heading2", "Heading3")
                                val next = order[(order.indexOf(p.style).coerceAtLeast(0) + 1) % order.size]
                                update(index) { it.copy(style = next) }
                            }) { Text("Style") }
                            TextButton(onClick = { update(index) { it.copy(bold = !it.bold) } }) {
                                Text("B", fontWeight = FontWeight.Bold,
                                    color = if (p.bold) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurface)
                            }
                            TextButton(onClick = { update(index) { it.copy(italic = !it.italic) } }) {
                                Text("I", fontStyle = FontStyle.Italic,
                                    color = if (p.italic) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurface)
                            }
                            TextButton(onClick = { update(index) { it.copy(underline = !it.underline) } }) {
                                Text("U", textDecoration = androidx.compose.ui.text.style.TextDecoration.Underline,
                                    color = if (p.underline) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurface)
                            }
                            TextButton(onClick = { update(index) { it.copy(strike = !it.strike) } }) {
                                Text("S", textDecoration = androidx.compose.ui.text.style.TextDecoration.LineThrough,
                                    color = if (p.strike) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurface)
                            }
                        }
                        OutlinedTextField(p.text, { value -> update(index) { it.copy(text = value.take(50_000)) } },
                            Modifier.fillMaxWidth(), minLines = 1, maxLines = 8,
                            textStyle = MaterialTheme.typography.bodyMedium.merge(
                                MaterialTheme.typography.bodyMedium.copy(
                                    fontWeight = if (p.bold || p.style.startsWith("Heading")) FontWeight.Bold else FontWeight.Normal,
                                    fontStyle = if (p.italic) FontStyle.Italic else FontStyle.Normal)))
                        Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState())) {
                            TextButton(onClick = {
                                val order = listOf("left", "center", "right", "justify")
                                val next = order[(order.indexOf(p.alignment).coerceAtLeast(0) + 1) % order.size]
                                update(index) { it.copy(alignment = next) }
                            }) { Text("Align: ${p.alignment}") }
                            TextButton(onClick = { update(index) { it.copy(list = !it.list) } }) {
                                Text(if (p.list) "List on" else "List off")
                            }
                            TextButton(enabled = index > 0, onClick = {
                                val list = paragraphs.toMutableList()
                                val moved = list.removeAt(index); list.add(index - 1, moved); paragraphs = list; dirty = true
                            }) { Text("Up") }
                            TextButton(enabled = index < paragraphs.lastIndex, onClick = {
                                val list = paragraphs.toMutableList()
                                val moved = list.removeAt(index); list.add(index + 1, moved); paragraphs = list; dirty = true
                            }) { Text("Down") }
                            TextButton(enabled = paragraphs.size > 1, onClick = {
                                paragraphs = paragraphs.toMutableList().also { it.removeAt(index) }
                                dirty = true
                            }) { Text("Delete") }
                        }
                    }
                }
            }
        }
    }
}

@Composable
internal fun SheetsScreen(onBack: () -> Unit, initialUri: Uri? = null) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    var workbook by remember { mutableStateOf<SheetWorkbook?>(null) }
    var sheetIndex by remember { mutableIntStateOf(0) }
    var revision by remember { mutableIntStateOf(0) }
    var selected by remember { mutableStateOf("A1") }
    var editValue by remember { mutableStateOf("") }
    var filename by remember { mutableStateOf("Untitled.xlsx") }
    var warnings by remember { mutableStateOf(emptyList<String>()) }
    var message by remember { mutableStateOf("") }
    var busy by remember { mutableStateOf(false) }
    var dialog by remember { mutableStateOf("") }
    var newSheetName by remember { mutableStateOf("") }
    var address by remember { mutableStateOf("") }
    var colStart by remember { mutableIntStateOf(1) }
    var rowStart by remember { mutableIntStateOf(1) }

    var savedRevision by remember { mutableIntStateOf(0) }
    fun commitInput() {
        val wb = workbook ?: return
        val sheet = wb.sheets.getOrNull(sheetIndex) ?: return
        val ref = SheetRefs.normalize(selected) ?: return
        val original = sheet.cells[ref]
        if (original?.input.orEmpty() == editValue) return
        if (editValue.isEmpty()) sheet.cells.remove(ref)
        else sheet.cells[ref] = (original ?: SheetCell("")).copy(input = editValue)
        wb.invalidate()
        revision++
    }
    fun newWorkbook() {
        val wb = SheetWorkbook(mutableListOf(SheetData("Sheet1")))
        workbook = wb; sheetIndex = 0; selected = "A1"; editValue = ""; filename = "Untitled.xlsx"
        warnings = emptyList(); revision++; savedRevision = revision; rowStart = 1; colStart = 1
    }
    fun loadXlsx(uri: Uri, csv: Boolean) {
        scope.launch {
            busy = true
            try {
                val name = context.contentResolver.query(uri, arrayOf(android.provider.OpenableColumns.DISPLAY_NAME),
                    null, null, null)?.use { c -> if (c.moveToFirst()) c.getString(0) else null } ?: "Workbook.xlsx"
                val (wb, warn) = withContext(Dispatchers.IO) {
                    val bytes = context.contentResolver.openInputStream(uri)?.use { DocumentImaging.readBounded(it) }
                        ?: error("File is unavailable")
                    if (csv) SheetWorkbook(mutableListOf(SheetEngine.parseCsv(bytes))) to emptyList<String>()
                    else SheetEngine.parseXlsx(bytes)
                }
                workbook = wb; sheetIndex = 0; selected = "A1"; editValue = ""
                editValue = wb.sheets.firstOrNull()?.cells?.get("A1")?.input.orEmpty()
                filename = name; warnings = warn; revision++; savedRevision = revision
                rowStart = 1; colStart = 1
                message = "Opened ${wb.sheets.size} sheet${if (wb.sheets.size == 1) "" else "s"}"
            } catch (e: Exception) { message = e.message?.take(140) ?: "Could not open this spreadsheet" }
            finally { busy = false }
        }
    }
    val chooseXlsx = rememberLauncherForActivityResult(OpenDocument()) { uri -> if (uri != null) loadXlsx(uri, false) }
    val chooseCsv = rememberLauncherForActivityResult(OpenDocument()) { uri -> if (uri != null) loadXlsx(uri, true) }
    LaunchedEffect(Unit) {
        if (initialUri != null) loadXlsx(initialUri, initialUri.toString().contains(".csv", true))
    }
    fun save(kind: String) {
        if (busy) return
        commitInput()
        val wb = workbook?.let { SheetWorkbook(it.sheets.map { s -> s.copyOf() }.toMutableList()) } ?: return
        val saving = revision
        scope.launch {
            busy = true
            try {
                val sheet = wb.sheets.getOrNull(sheetIndex) ?: wb.sheets.first()
                val (bytes, mime, outName) = withContext(Dispatchers.IO) {
                    when (kind) {
                        "ods" -> Triple(OpenDocumentWriter.workbook(wb), "application/vnd.oasis.opendocument.spreadsheet",
                            safeFileName(filename.substringBeforeLast('.') + ".ods"))
                        "csv" -> Triple(SheetEngine.writeCsv(sheet, wb), "text/csv",
                            safeFileName(filename.substringBeforeLast('.') + "-${sheet.name}.csv"))
                        else -> Triple(SheetEngine.writeXlsx(wb),
                            "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet",
                            safeFileName(filename.substringBeforeLast('.') + ".xlsx"))
                    }
                }
                if (kind == "share") {
                    val uri = withContext(Dispatchers.IO) { shareBytes(context, bytes, outName, mime) }
                    launchShare(context, uri, mime, "Share spreadsheet")
                } else {
                    withContext(Dispatchers.IO) { saveToDownloads(context, bytes, outName, mime) }
                    message = "Saved $outName to ${destinationLabel()}"
                    if (kind.startsWith("xlsx")) { filename = outName; savedRevision = saving }
                }
            } catch (e: Exception) { message = e.message?.take(140) ?: "Save failed" }
            finally { busy = false }
        }
    }

    val unapplied = editValue != workbook?.sheets?.getOrNull(sheetIndex)?.cells?.get(selected)?.input.orEmpty()
    val guard = rememberEditGuard(unapplied || revision != savedRevision,busy)
    BackHandler { guard(onBack) }
    ToolScreen("Sheets", "$filename${if (workbook == null) "" else " · ${workbook!!.sheets.size} sheet(s)"}", { guard(onBack) }, actions = {
        if (busy) CircularProgressIndicator(Modifier.size(22.dp), strokeWidth = 2.dp)
        TextButton(onClick = { guard { newWorkbook() } }) { Text("New") }
        TextButton(onClick = { guard { dialog = "open" } }) { Text("Open") }
        TextButton(enabled = workbook != null && !busy, onClick = { save("xlsx") }) { Text("Save") }
    }) {
        MessageBanner(message) { message = "" }
        warnings.forEach { w ->
            Text("Import note · $w", Modifier.padding(horizontal = 12.dp, vertical = 2.dp),
                style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        val wb = workbook
        if (wb == null) {
            Column(Modifier.fillMaxWidth().weight(1f).verticalScroll(rememberScrollState()).padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp)) {
                EmptyState("Spreadsheet editor", "Open an XLSX or CSV workbook, or create a new sheet. Formulas recalculate locally with cycle detection and offline dependencies.")
                ActionButton("New spreadsheet", primary = true) { newWorkbook() }
                ActionButton("Open XLSX or ODS") { chooseXlsx.launch(arrayOf("*/*")) }
                ActionButton("Open CSV") { chooseCsv.launch(arrayOf("text/*", "*/*")) }
            }
            return@ToolScreen
        }
        if (wb.sheets.isEmpty()) wb.sheets.add(SheetData("Sheet1"))
        sheetIndex = sheetIndex.coerceIn(0, wb.sheets.size - 1)
        val sheet = wb.sheets[sheetIndex]
        val evaluator = remember(wb,revision) { FormulaEvaluator(wb) }
        val selectedCell = sheet.cells[selected]
        val computed = evaluator.formatted(sheet, selected)
        ChipRow {
            wb.sheets.forEachIndexed { i, s ->
                SmallChip(s.name, i == sheetIndex) {
                    commitInput(); sheetIndex = i; selected = "A1"; editValue = s.cells["A1"]?.input.orEmpty(); rowStart = 1; colStart = 1
                }
            }
            ActionButton("+ Sheet") { newSheetName = "Sheet${wb.sheets.size + 1}"; dialog = "sheet" }
            ActionButton("Rename") { newSheetName = sheet.name; dialog = "rename" }
        }
        Row(Modifier.fillMaxWidth().padding(horizontal = 12.dp), verticalAlignment = Alignment.CenterVertically) {
            TextButton(onClick = { address = selected; dialog = "address" }) { Text(selected) }
            OutlinedTextField(editValue, { editValue = it.take(8000) },
                Modifier.weight(1f), singleLine = true, label = { Text("Value or =FORMULA") })
            TextButton(onClick = {
                commitInput()
            }) { Text("Apply") }
        }
        Text("Computed: ${computed.ifBlank { "—" }}", Modifier.padding(horizontal = 12.dp),
            style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
        ChipRow {
            ActionButton("Bold") {
                val cell = sheet.cells[selected] ?: SheetCell("")
                cell.style = cell.style.copy(bold = !cell.style.bold)
                sheet.cells[selected] = cell; revision++
            }
            ActionButton("Italic") {
                val cell = sheet.cells[selected] ?: SheetCell("")
                cell.style = cell.style.copy(italic = !cell.style.italic)
                sheet.cells[selected] = cell; revision++
            }
            ActionButton("Number format") { dialog = "format" }
            ActionButton("Fill") {
                val cell = sheet.cells[selected] ?: SheetCell("")
                val fills = listOf<Int?>(null, 0xFFFFF3A8.toInt(), 0xFFCDE7FF.toInt(), 0xFFD8F5D0.toInt(), 0xFFFFD6D6.toInt())
                val next = fills[(fills.indexOf(cell.style.fill).coerceAtLeast(0) + 1) % fills.size]
                cell.style = cell.style.copy(fill = next)
                sheet.cells[selected] = cell; revision++
            }
            ActionButton("Clear cell") {
                sheet.cells.remove(selected); editValue = ""; wb.invalidate(); revision++
            }
            ActionButton("Col ◀", enabled = colStart > 1) { colStart = (colStart - 6).coerceAtLeast(1) }
            ActionButton("Col ▶", enabled = colStart + 5 < 16384) { colStart = (colStart + 6).coerceAtMost(16379) }
            ActionButton("Row ▲", enabled = rowStart > 1) { rowStart = (rowStart - 24).coerceAtLeast(1) }
            ActionButton("Row ▼", enabled = rowStart + 23 < 1048576) { rowStart = (rowStart + 24).coerceAtMost(1048553) }
            ActionButton("ODS · values and local formulas", enabled = !busy) { save("ods") }
            ActionButton("CSV") { save("csv") }
            ActionButton("Share") { save("share") }
        }
        val gridScroll = rememberScrollState()
        Column(Modifier.fillMaxWidth().weight(1f).verticalScroll(rememberScrollState()).padding(horizontal = 8.dp)) {
            Row(Modifier.horizontalScroll(gridScroll)) {
                Box(Modifier.width(38.dp).height(30.dp))
                for (c in 0 until 6) {
                    val ref = SheetRefs.colName(colStart + c)
                    Box(Modifier.width(94.dp).height(30.dp), contentAlignment = Alignment.Center) {
                        Text(ref, style = MaterialTheme.typography.labelMedium, fontWeight = FontWeight.SemiBold)
                    }
                }
            }
            for (r in rowStart until rowStart + 24) {
                Row(Modifier.horizontalScroll(gridScroll)) {
                    Box(Modifier.width(38.dp).height(36.dp), contentAlignment = Alignment.Center) {
                        Text(r.toString(), style = MaterialTheme.typography.labelSmall)
                    }
                    for (c in 0 until 6) {
                        val ref = SheetRefs.colName(colStart + c) + r
                        val cell = sheet.cells[ref]
                        val isSelected = ref == selected
                        val fill = cell?.style?.fill?.let { Color(it) } ?: Color.Transparent
                        Box(Modifier.width(94.dp).height(36.dp)
                            .background(fill)
                            .border(if (isSelected) 2.dp else .5.dp,
                                if (isSelected) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.outline.copy(alpha = .35f))
                            .clickable {
                                commitInput()
                                selected = ref
                                editValue = sheet.cells[ref]?.input.orEmpty()
                            }.padding(horizontal = 4.dp), contentAlignment = Alignment.CenterStart) {
                            Text(evaluator.formatted(sheet, ref),
                                color = if (cell?.style?.fill != null) Color.Black else MaterialTheme.colorScheme.onSurface,
                                fontSize = 11.sp, maxLines = 1, overflow = TextOverflow.Ellipsis,
                                fontWeight = if (cell?.style?.bold == true) FontWeight.Bold else FontWeight.Normal,
                                fontStyle = if (cell?.style?.italic == true) FontStyle.Italic else FontStyle.Normal)
                        }
                    }
                }
            }
            Spacer(Modifier.height(18.dp))
        }
        Text("Grid: ${wb.sheets.size} sheet(s) · ${sheet.cells.size} populated cells · formulas: SUM, AVERAGE, MIN, MAX, COUNT, IF, ROUND, LOWER/UPPER and more",
            Modifier.padding(horizontal = 12.dp), style = MaterialTheme.typography.labelSmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant)
    }
    if (dialog == "open") {
        AlertDialog(onDismissRequest = { dialog = "" }, title = { Text("Open spreadsheet") },
            text = { Text("Choose an XLSX, ODS or CSV file. Unsupported features such as charts are reported explicitly.") },
            confirmButton = {
                TextButton(onClick = { dialog = ""; chooseXlsx.launch(arrayOf("*/*")) }) { Text("Open XLSX or ODS") }
            },
            dismissButton = {
                TextButton(onClick = { dialog = ""; chooseCsv.launch(arrayOf("text/*", "*/*")) }) { Text("Open CSV") }
            })
    }
    if (dialog == "address") {
        val position = SheetRefs.parse(address)
        AlertDialog(onDismissRequest = { dialog = "" }, title = { Text("Go to cell") },
            text = { OutlinedTextField(address, { address = it.take(16) }, label = { Text("Cell address") },
                singleLine = true, isError = position == null) },
            confirmButton = { TextButton(enabled = position != null, onClick = {
                val (col,row) = requireNotNull(position)
                commitInput()
                selected = SheetRefs.colName(col) + row
                colStart = col.coerceAtMost(16379)
                rowStart = row.coerceAtMost(1048553)
                editValue = workbook?.sheets?.get(sheetIndex)?.cells?.get(selected)?.input.orEmpty()
                dialog = ""
            }) { Text("Go") } },
            dismissButton = { TextButton(onClick = { dialog = "" }) { Text("Cancel") } })
    }
    if (dialog == "format") {
        val sheet = workbook?.sheets?.get(sheetIndex)
        AlertDialog(onDismissRequest = { dialog = "" }, title = { Text("Format $selected") },
            text = {
                Column(Modifier.verticalScroll(rememberScrollState())) {
                    for ((id, label) in listOf(0 to "General", 1 to "Integer", 2 to "Two decimals",
                        3 to "1,234", 4 to "1,234.00", 9 to "Percent", 10 to "Percent with decimals", 14 to "Date")) {
                        TextButton(onClick = {
                            commitInput()
                            val cell = sheet?.cells?.getOrPut(selected) { SheetCell("") }
                            if (cell != null) {
                                cell.style = cell.style.copy(numberFormat = id)
                                revision++
                            }
                            dialog = ""
                        }) { Text(if ((sheet?.cells?.get(selected)?.style?.numberFormat ?: 0) == id) "✓ $label" else label) }
                    }
                }
            }, confirmButton = { TextButton(onClick = { dialog = "" }) { Text("Close") } })
    }
    if (dialog == "sheet" || dialog == "rename") {
        val wb = workbook
        AlertDialog(onDismissRequest = { dialog = "" },
            title = { Text(if (dialog == "sheet") "Add sheet" else "Rename sheet") },
            text = { OutlinedTextField(newSheetName, { newSheetName = it.take(31) }, label = { Text("Sheet name") }, singleLine = true) },
            confirmButton = {
                TextButton(enabled = newSheetName.isNotBlank() && wb != null, onClick = {
                    val target = wb ?: return@TextButton
                    val clean = newSheetName.trim().take(31).ifBlank { "Sheet" }
                    if (clean.any { it in "[]:*?/\\" || it.isISOControl() } || clean.startsWith("'") || clean.endsWith("'") ||
                        target.sheets.withIndex().any { (i,s) -> (dialog == "sheet" || i != sheetIndex) && clean.equals(s.name,true) }) {
                        message = "Choose a valid, unique sheet name"
                        dialog = ""
                        return@TextButton
                    }
                    commitInput()
                    if (dialog == "sheet") {
                        if (target.sheets.size >= 64) { message = "Workbook sheet limit reached" }
                        else {
                            target.sheets.add(SheetData(clean)); sheetIndex = target.sheets.lastIndex
                            selected = "A1"; editValue = ""
                        }
                    } else {
                        try { target.rename(sheetIndex,clean) } catch (e: IllegalArgumentException) {
                            message = e.message ?: "Could not rename sheet"
                            dialog = ""
                            return@TextButton
                        }
                        editValue = target.sheets[sheetIndex].cells[selected]?.input.orEmpty()
                    }
                    target.invalidate(); dialog = ""; revision++
                }) { Text("Save") }
            },
            dismissButton = { TextButton(onClick = { dialog = "" }) { Text("Cancel") } })
    }
    if (busy) {
        Box(Modifier.fillMaxSize().background(Color.Black.copy(alpha = .25f)), contentAlignment = Alignment.Center) {
            CircularProgressIndicator()
        }
    }
}
