package io.prism.pocket

import android.graphics.Bitmap
import android.net.Uri
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts.OpenDocument
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File
import kotlin.math.roundToInt

@Composable
private fun StrokePad(
    strokes: MutableList<List<Offset>>,
    color: Color,
    modifier: Modifier = Modifier
) {
    var active by remember { mutableStateOf(emptyList<Offset>()) }
    var canvasSize by remember { mutableStateOf(IntSize.Zero) }
    Surface(modifier = modifier, shape = RoundedCornerShape(16.dp),
        color = Color.White, border = androidx.compose.foundation.BorderStroke(1.dp, Color(0xFFCBD5E1))) {
        Canvas(Modifier.fillMaxWidth().height(180.dp).pointerInput(Unit) {
            detectDragGestures(
                onDragStart = { pos ->
                    active = listOf(Offset((pos.x / size.width).coerceIn(0f, 1f),
                        (pos.y / size.height).coerceIn(0f, 1f)))
                },
                onDrag = { change, _ ->
                    change.consume()
                    val p = change.position
                    active = active + Offset((p.x / size.width).coerceIn(0f, 1f),
                        (p.y / size.height).coerceIn(0f, 1f))
                },
                onDragEnd = {
                    if (active.isNotEmpty()) strokes.add(active)
                    active = emptyList()
                },
                onDragCancel = { active = emptyList() }
            )
        }) {
            fun draw(list: List<Offset>) {
                if (list.isEmpty()) return
                val pts = list.map { Offset(it.x * size.width, it.y * size.height) }
                if (pts.size == 1) {
                    drawCircle(color, 4f, pts[0]); return
                }
                val path = Path().apply {
                    moveTo(pts[0].x, pts[0].y)
                    for (i in 1 until pts.size) lineTo(pts[i].x, pts[i].y)
                }
                drawPath(path, color, style = Stroke(4.5f, cap = StrokeCap.Round, join = StrokeJoin.Round))
            }
            strokes.forEach { draw(it) }
            draw(active)
        }
    }
}

private fun parsePageRange(text: String, count: Int): List<Int> {
    val out = LinkedHashSet<Int>()
    for (part in text.split(',')) {
        val clean = part.trim()
        if (clean.isEmpty()) continue
        val dash = clean.indexOf('-')
        if (dash > 0) {
            val a = clean.substring(0, dash).trim().toIntOrNull() ?: continue
            val b = clean.substring(dash + 1).trim().toIntOrNull() ?: continue
            val lo = minOf(a, b).coerceAtLeast(1); val hi = maxOf(a, b).coerceAtMost(count)
            for (i in lo..hi) out.add(i - 1)
        } else {
            val n = clean.toIntOrNull() ?: continue
            if (n in 1..count) out.add(n - 1)
        }
        if (out.size > 20_000) break
    }
    return out.toList()
}

@Composable
internal fun PdfStudioScreen(
    initialBytes: ByteArray?,
    initialName: String,
    onBack: () -> Unit
) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    var editor by remember { mutableStateOf<PdfEditor?>(null) }
    var documentName by remember { mutableStateOf(initialName.ifBlank { "Document.pdf" }) }
    var revision by remember { mutableIntStateOf(0) }
    var page by remember { mutableIntStateOf(0) }
    var preview by remember { mutableStateOf<Bitmap?>(null) }
    var message by remember { mutableStateOf("") }
    var busy by remember { mutableStateOf(false) }
    var passwordBytes by remember { mutableStateOf<ByteArray?>(null) }
    var passwordName by remember { mutableStateOf("") }
    var pendingPassword by remember { mutableStateOf("") }
    var passwordError by remember { mutableStateOf("") }
    var dialog by remember { mutableStateOf("") }
    var showCrop by remember { mutableStateOf(false) }
    var cropL by remember { mutableFloatStateOf(0f) }
    var cropT by remember { mutableFloatStateOf(0f) }
    var cropR by remember { mutableFloatStateOf(1f) }
    var cropB by remember { mutableFloatStateOf(1f) }
    var textInput by remember { mutableStateOf("") }
    var textSize by remember { mutableFloatStateOf(16f) }
    var noteInput by remember { mutableStateOf("") }
    var bookmarkInput by remember { mutableStateOf("") }
    var metaTitle by remember { mutableStateOf("") }
    var metaAuthor by remember { mutableStateOf("") }
    var metaSubject by remember { mutableStateOf("") }
    var metaKeywords by remember { mutableStateOf("") }
    var userPassword by remember { mutableStateOf("") }
    var ownerPassword by remember { mutableStateOf("") }
    var rasterMax by remember { mutableFloatStateOf(1800f) }
    var rasterQuality by remember { mutableFloatStateOf(80f) }
    var rasterOcr by remember { mutableStateOf(false) }
    var splitRange by remember { mutableStateOf("") }
    val signatureStrokes = remember { mutableStateListOf<List<Offset>>() }
    val inkStrokes = remember { mutableStateListOf<List<Offset>>() }

    var placement by remember { mutableStateOf(PdfMarkBounds()) }
    var savedRevision by remember { mutableIntStateOf(0) }
    data class Edit(val snapshot: PdfEditor, val index: Int, val original: Boolean)
    val undo = remember { mutableStateListOf<Edit>() }
    val redo = remember { mutableStateListOf<Edit>() }
    var input by remember { mutableStateOf<PdfInput?>(null) }
    var originalRevision by remember { mutableIntStateOf(0) }
    var insertAfter by remember { mutableStateOf(false) }
    val formValues = remember { mutableStateMapOf<String, String>() }
    val locked = input?.protected == true

    fun checkpoint() {
        val current = editor ?: return
        undo.add(Edit(current.clone(),page,revision == originalRevision))
        while (undo.size > 24 || (undo.size > 1 && undo.sumOf { it.snapshot.pageCount } > 16000)) undo.removeAt(0)
        redo.clear()
    }

    fun history(from: MutableList<Edit>, to: MutableList<Edit>) {
        val current = editor ?: return
        if (from.isEmpty() || busy) return
        val previous = from.removeAt(from.lastIndex)
        to.add(Edit(current,page,revision == originalRevision))
        editor = previous.snapshot
        page = previous.index
        revision++
        if (previous.original) originalRevision = revision
        preview = null
        showCrop = false
    }

    suspend fun loadBytes(bytes: ByteArray, name: String, password: String? = null) {
        try {
            val (data, opened) = withContext(Dispatchers.IO) {
                val data = PdfExchange.read(context, bytes, password)
                data to PdfEditor.open(data.plain)
            }
            undo.clear(); redo.clear(); savedRevision = revision + 1
            input = data
            userPassword = ""
            ownerPassword = ""
            formValues.clear()
            dialog = ""
            preview = null
            showCrop = false
            originalRevision = revision + 1
            editor = opened
            documentName = name.ifBlank { "Document.pdf" }
            page = 0
            revision++
            passwordBytes = null
            message = "Opened ${opened.pageCount} page${if (opened.pageCount == 1) "" else "s"}" +
                if (data.protected) " · encrypted" else ""
        } catch (e: Exception) {
            val msg = e.message.orEmpty()
            if (msg.contains("password", true) || msg.contains("encrypt", true) || msg.contains("security", true)) {
                passwordBytes = bytes; passwordName = name
                passwordError = if (msg.contains("Owner password")) msg else if (password == null) "This PDF is password protected. Enter its password." else "Password did not match. Try again."
            } else {
                message = msg.take(140).ifBlank { "This file could not be opened as a PDF" }
            }
        }
    }

    LaunchedEffect(Unit) {
        if (initialBytes != null) loadBytes(initialBytes, initialName)
    }
    val openPdf = rememberLauncherForActivityResult(OpenDocument()) { uri ->
        if (uri != null) scope.launch {
            busy = true
            try {
                val bytes = withContext(Dispatchers.IO) {
                    context.contentResolver.openInputStream(uri)?.use { DocumentImaging.readBounded(it) }
                        ?: error("File is unavailable")
                }
                val name = context.contentResolver.query(uri, arrayOf(android.provider.OpenableColumns.DISPLAY_NAME),
                    null, null, null)?.use { c -> if (c.moveToFirst()) c.getString(0) else null } ?: "Document.pdf"
                loadBytes(bytes, name)
            } catch (e: Exception) { message = e.message?.take(140) ?: "Could not open the PDF" }
            finally { busy = false }
        }
    }
    var imageAsPage by remember { mutableStateOf(false) }
    val pickImage = rememberLauncherForActivityResult(OpenDocument()) { uri ->
        if (uri != null) scope.launch {
            val ed = editor ?: return@launch
            try {
                val bmp = withContext(Dispatchers.IO) { DocumentImaging.decode(context.contentResolver, uri, 1600) }
                try {
                    val jpeg = DocumentImaging.jpeg(bmp, 90)
                    checkpoint()
                    if (imageAsPage) {
                        val sheet = PdfImagePage(595f, 595f * bmp.height / bmp.width, jpeg, bmp.width, bmp.height)
                        ed.insert(PdfEditor.open(PdfWriter.build(listOf(sheet))), page + 1)
                        page++
                    } else ed.addImageOverlay(page, jpeg, bmp.width, bmp.height, placement.left, placement.top, placement.width, placement.height)
                } finally { bmp.recycle() }
                revision++; dialog = ""; message = if (imageAsPage) "Inserted image page" else "Image overlay added to page ${page + 1}"
            } catch (e: Exception) { message = e.message?.take(120) ?: "Could not add image" }
        }
    }
    val mergePicker = rememberLauncherForActivityResult(OpenDocument()) { uri ->
        if (uri != null) scope.launch {
            val ed = editor ?: return@launch
            busy = true
            try {
                val other = withContext(Dispatchers.IO) {
                    val bytes = context.contentResolver.openInputStream(uri)?.use { DocumentImaging.readBounded(it) }
                        ?: error("File is unavailable")
                    val other = PdfExchange.read(context, bytes, null)
                    require(!other.hasForm && !other.complexCatalog && !other.protected) {
                        "Merge requires an unlocked PDF without forms or advanced catalog features"
                    }
                    PdfEditor.open(other.plain)
                }
                checkpoint()
                ed.insert(other, if (insertAfter) page + 1 else ed.pages.size)
                revision++
                message = "Merged ${other.pageCount} pages · total ${ed.pageCount}"
            } catch (e: Exception) { message = e.message?.take(140) ?: "Could not merge this PDF" }
            finally { busy = false }
        }
    }

    // Render a clean snapshot of the current editor state. This also exercises
    // the real serializer on every structural edit.
    LaunchedEffect(revision, page, editor?.pageCount) {
        val ed = editor ?: return@LaunchedEffect
        val currentPage = page.coerceIn(0, (ed.pageCount - 1).coerceAtLeast(0))
        if (currentPage != page) { page = currentPage; return@LaunchedEffect }
        try {
            val bmp = withContext(Dispatchers.IO) {
                val bytes = if (revision == originalRevision) requireNotNull(input).plain
                    else ed.save(compress = false, removeEncryption = true)
                val dir = File(context.cacheDir, "pdfstudio").apply { mkdirs() }
                val file = File(dir, "preview-${System.nanoTime()}.pdf")
                file.writeBytes(bytes)
                try {
                    DocumentImaging.renderPdfPage(context, Uri.fromFile(file), currentPage, 1600).first
                } finally { file.delete() }
            }
            preview = bmp
        } catch (e: Exception) {
            message = "Preview failed: ${e.message?.take(120)}"
        }
    }

    fun exportPdf(mode: String) {
        val ed = editor ?: return
        scope.launch {
            busy = true
            try {
                val out = withContext(Dispatchers.IO) {
                    val plain = if (revision == originalRevision) requireNotNull(input).plain
                        else ed.save(compress = true, removeEncryption = true)
                    if (mode == "protect") PdfExchange.protect(plain, userPassword, ownerPassword)
                    else {
                        require(!locked || mode == "unlock") { "Choose a new password or explicitly remove protection" }
                        plain
                    }
                }
                val name = safeFileName(documentName.substringBeforeLast('.') + ".pdf", "PRISM.pdf")
                when (mode) {
                    "save", "protect", "unlock" -> {
                        withContext(Dispatchers.IO) { DocumentImaging.savePdf(context, out, name) }
                        savedRevision = revision
                        message = "Saved $name to ${destinationLabel()}"
                    }
                    "share" -> {
                        val uri = shareBytes(context, out, name, "application/pdf")
                        launchShare(context, uri, "application/pdf", "Share PDF")
                        message = "PDF ready to share"
                    }
                    "images" -> {
                        withContext(Dispatchers.IO) {
                            val dir = File(context.cacheDir, "pdfstudio").apply { mkdirs() }
                            val tmp = File(dir, "images-${System.nanoTime()}.pdf").apply { writeBytes(out) }
                            try {
                                val count = DocumentImaging.renderPdfPage(context, Uri.fromFile(tmp), 0, 600).second
                                for (i in 0 until count) {
                                    val (bmp, _) = DocumentImaging.renderPdfPage(context, Uri.fromFile(tmp), i, 2400)
                                    try { DocumentImaging.saveImage(context, bmp, "${documentName.substringBeforeLast('.')}-${i + 1}.jpg") }
                                    finally { bmp.recycle() }
                                }
                            } finally { tmp.delete() }
                        }
                        message = "Exported ${ed.pageCount} page image${if (ed.pageCount == 1) "" else "s"} to ${destinationLabel(true)}"
                    }
                }
                dialog = ""
                userPassword = ""
                ownerPassword = ""
            } catch (e: Exception) { dialog = ""; message = e.message?.take(140) ?: "Could not save PDF" }
            finally { busy = false }
        }
    }

    fun rasterizeExport(action: String) {
        val ed = editor ?: return
        scope.launch {
            busy = true
            try {
                val out = withContext(Dispatchers.IO) {
                    val source = ed.save(compress = true, removeEncryption = true)
                    val dir = File(context.cacheDir, "pdfstudio").apply { mkdirs() }
                    val tmp = File(dir, "source-${System.nanoTime()}.pdf").apply { writeBytes(source) }
                    try {
                        val pages = ArrayList<PdfImagePage>(ed.pageCount)
                        for (i in 0 until ed.pageCount) {
                            val (bmp, _) = DocumentImaging.renderPdfPage(context, Uri.fromFile(tmp), i, rasterMax.roundToInt())
                            try {
                                val jpeg = DocumentImaging.jpeg(bmp, rasterQuality.roundToInt().coerceIn(35, 100))
                                val pageW = 595f
                                val pageH = (595f * bmp.height / bmp.width.coerceAtLeast(1)).coerceIn(120f, 2400f)
                                val text = if (rasterOcr) {
                                    val ocr = OcrEngine.recognize(bmp)
                                    OcrEngine.searchableTextOps(ocr, pageW, pageH)
                                } else emptyList()
                                pages.add(PdfImagePage(pageW, pageH, jpeg, bmp.width, bmp.height, text = text))
                            } finally { bmp.recycle() }
                        }
                        PdfWriter.build(pages, ed.metadata, ed.bookmarks.take(500))
                    } finally { tmp.delete() }
                }
                val suffix = if (rasterOcr) "-searchable" else "-compressed"
                val name = safeFileName(documentName.substringBeforeLast('.') + suffix + ".pdf", "PRISM$suffix.pdf")
                if (action == "share") {
                    val uri = shareBytes(context, out, name, "application/pdf")
                    launchShare(context, uri, "application/pdf", "Share PDF")
                    message = "Searchable PDF ready to share"
                } else {
                    withContext(Dispatchers.IO) { DocumentImaging.savePdf(context, out, name) }
                    message = "Saved ${formatBytes(out.size.toLong())} PDF · OCR ${if (rasterOcr) "on" else "off"}"
                }
                dialog = ""
            } catch (e: Exception) { message = e.message?.take(140) ?: "Export failed" }
            finally { busy = false }
        }
    }

    val guard = rememberEditGuard(savedRevision != revision, busy)
    BackHandler {
        if (showCrop) showCrop = false else guard(onBack)
    }

    ToolScreen("PDF Studio", if (editor == null) "Native PDF toolkit" else "$documentName · ${editor!!.pageCount} pages",
        { guard(onBack) }, actions = {
            if (busy) CircularProgressIndicator(Modifier.size(22.dp), strokeWidth = 2.dp)
            TextButton(enabled = !busy, onClick = { guard { openPdf.launch(arrayOf("application/pdf", "*/*")) } }) { Text("Open") }
            TextButton(enabled = editor != null && !busy, onClick = { dialog = if (locked) "password" else "export" }) { Text("Export") }
        }) {
        MessageBanner(message) { message = "" }
        val ed = editor
        if (ed == null) {
            Column(Modifier.fillMaxWidth().weight(1f).verticalScroll(rememberScrollState()).padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp)) {
                EmptyState("Open a PDF to edit", "Merge, split, extract, rotate, crop, annotate, sign, watermark, protect with a password, compress or create a searchable OCR copy. All processing stays offline.")
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    ActionButton("Open PDF", primary = true) { openPdf.launch(arrayOf("application/pdf", "*/*")) }
                    ActionButton("Create blank PDF", enabled = !busy) {
                        scope.launch {
                            val bytes = withContext(Dispatchers.IO) { PdfWriter.build(listOf(PdfImagePage(null, 595, 842))) }
                            loadBytes(bytes, "Untitled.pdf")
                        }
                    }
                }
                GlassCard(Modifier.fillMaxWidth()) {
                    Text("PDF toolkit", style = MaterialTheme.typography.titleMedium)
                    Text("Pages · extract, insert, reorder, duplicate, rotate, crop\nOverlays · text, images, watermarks, visual signatures\nAnnotations · sticky notes, highlights, free text, ink\nSecurity · AES-256 password protection and removal (not certificate signing)\nExport · searchable OCR PDF, page images, compressed raster PDF",
                        style = MaterialTheme.typography.bodyMedium)
                    Spacer(Modifier.height(6.dp))
                    Text("Visual signatures are drawn marks, not cryptographic certificates. OCR creates an invisible text layer.",
                        style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                }
            }
        } else {
            ChipRow {
                if (input?.hasForm != true) {
                ActionButton("Undo",enabled = undo.isNotEmpty() && !busy) { history(undo,redo) }
                ActionButton("Redo",enabled = redo.isNotEmpty() && !busy) { history(redo,undo) }
                ActionButton("Merge PDF", enabled = !busy) { insertAfter = false; mergePicker.launch(arrayOf("application/pdf")) }
                ActionButton("Insert after page", enabled = !busy) { insertAfter = true; mergePicker.launch(arrayOf("application/pdf")) }
                ActionButton("Split / extract", enabled = !busy && !locked) { dialog = "split" }
                ActionButton("Metadata & bookmarks") {
                    metaTitle = ed.metadata.title; metaAuthor = ed.metadata.author
                    metaSubject = ed.metadata.subject; metaKeywords = ed.metadata.keywords
                    bookmarkInput = ed.bookmarks.firstOrNull { it.page == page }?.title.orEmpty()
                    dialog = "meta"
                }
                } else ActionButton("Fill form", enabled = !busy) { dialog = "form" }
                ActionButton("Password") {
                    userPassword = ""; ownerPassword = ""; dialog = "password"
                }
                if (input?.hasForm != true) {
                ActionButton("Overlays") { dialog = "overlays" }
                ActionButton("Annotations") { dialog = "annotations" }
                ActionButton("OCR / compress", enabled = !locked) { dialog = "raster" }
                }
            }
            Column(Modifier.fillMaxWidth().weight(1f).verticalScroll(rememberScrollState()).padding(horizontal = 12.dp)) {
                if (locked) Text("Protected source. Export with a new password or explicitly save an unlocked copy before extracting pages.")
                if (input?.complexCatalog == true) Text("Page edits rebuild the PDF and may omit attachments, layers, tags or advanced navigation. The original stays intact.")
                // Page nav
                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    ActionButton("Prev", enabled = page > 0) { page = (page - 1).coerceAtLeast(0) }
                    Text("Page ${page + 1} / ${ed.pageCount}", Modifier.padding(horizontal = 8.dp),
                        style = MaterialTheme.typography.labelLarge)
                    ActionButton("Next", enabled = page + 1 < ed.pageCount) { page = (page + 1).coerceAtMost(ed.pageCount - 1) }
                    if (locked) Text(" Encrypted", color = MaterialTheme.colorScheme.primary,
                        style = MaterialTheme.typography.labelSmall)
                }
                val bmp = preview
                if (bmp != null) {
                    Image(bmp.asImageBitmap(), "PDF page ${page + 1}",
                        Modifier.fillMaxWidth().heightIn(max = 460.dp).padding(vertical = 6.dp),
                        contentScale = ContentScale.Fit)
                } else {
                    Box(Modifier.fillMaxWidth().height(260.dp), contentAlignment = Alignment.Center) { CircularProgressIndicator() }
                }
                if (input?.hasForm == true) {
                    Text("Form mode preserves the original field structure. Only supported editable fields are listed.")
                    return@Column
                }
                ChipRow {
                    ActionButton("Rotate") { checkpoint(); ed.rotatePage(page, 90); revision++ }
                    ActionButton("Crop") {
                        cropL = 0f; cropT = 0f; cropR = 1f; cropB = 1f; showCrop = !showCrop
                    }
                    ActionButton("Delete", enabled = ed.pageCount > 1) {
                        checkpoint(); ed.removePage(page); page = page.coerceAtMost(ed.pageCount - 1); revision++
                    }
                    ActionButton("Duplicate", enabled = ed.pageCount < 20_000) {
                        checkpoint(); ed.duplicatePage(page); page++; revision++
                    }
                    ActionButton("Move left", enabled = page > 0) {
                        checkpoint(); ed.reorder(page, page - 1); page--; revision++
                    }
                    ActionButton("Move right", enabled = page + 1 < ed.pageCount) {
                        checkpoint(); ed.reorder(page, page + 1); page++; revision++
                    }
                    ActionButton("Extract page", enabled = !locked) {
                        val out = PdfEditor.merge(listOf(ed.extract(listOf(page))))
                        scope.launch {
                            busy = true
                            try {
                                val bytes = withContext(Dispatchers.IO) { out.save(compress = true, removeEncryption = true) }
                                val name = "PRISM-page-${page + 1}.pdf"
                                withContext(Dispatchers.IO) { DocumentImaging.savePdf(context, bytes, name) }
                                message = "Extracted page ${page + 1} to ${destinationLabel()}"
                            } catch (e: Exception) { message = e.message?.take(120) ?: "Extract failed" }
                            finally { busy = false }
                        }
                    }
                    ActionButton("Insert image as page", onClick = { imageAsPage = true; pickImage.launch(arrayOf("image/*")) })
                }
                if (showCrop) {
                    GlassCard(Modifier.fillMaxWidth().padding(vertical = 8.dp)) {
                        Text("Crop page ${page + 1}", style = MaterialTheme.typography.titleSmall)
                        LabeledSlider("Left", cropL, 0f..0.45f, { cropL = it.coerceAtMost(cropR - .04f) }, "${(cropL * 100).roundToInt()}%")
                        LabeledSlider("Top", cropT, 0f..0.45f, { cropT = it.coerceAtMost(cropB - .04f) }, "${(cropT * 100).roundToInt()}%")
                        LabeledSlider("Right", cropR, 0.55f..1f, { cropR = it.coerceAtLeast(cropL + .04f) }, "${(cropR * 100).roundToInt()}%")
                        LabeledSlider("Bottom", cropB, 0.55f..1f, { cropB = it.coerceAtLeast(cropT + .04f) }, "${(cropB * 100).roundToInt()}%")
                        Row {
                            ActionButton("Apply crop", primary = true) {
                                runCatching { checkpoint(); ed.cropPage(page, cropL, cropT, cropR, cropB) }
                                    .onFailure { message = it.message?.take(120) ?: "Invalid crop" }
                                revision++; showCrop = false
                            }
                            ActionButton("Reset crop") { checkpoint(); ed.resetCrop(page); revision++; showCrop = false }
                        }
                    }
                }
                if (ed.bookmarks.isNotEmpty()) {
                    Text("Bookmarks", style = MaterialTheme.typography.titleSmall, modifier = Modifier.padding(top = 8.dp))
                    Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        ed.bookmarks.forEach { b ->
                            TextButton(onClick = { page = b.page.coerceIn(0, ed.pageCount - 1) }) {
                                Text("${b.title} · p${b.page + 1}")
                            }
                        }
                    }
                }
                Spacer(Modifier.height(24.dp))
            }
        }
    }

    if (passwordBytes != null) {
        AlertDialog(onDismissRequest = { passwordBytes = null; passwordError = "" },
            title = { Text("Password required") },
            text = {
                Column {
                    Text(passwordError, style = MaterialTheme.typography.bodySmall)
                    OutlinedTextField(pendingPassword, { pendingPassword = it.take(200) },
                        label = { Text("PDF password") }, singleLine = true,
                        visualTransformation = androidx.compose.ui.text.input.PasswordVisualTransformation())
                }
            },
            confirmButton = {
                TextButton(onClick = {
                    val bytes = passwordBytes ?: return@TextButton
                    val pwd = pendingPassword
                    pendingPassword = ""
                    scope.launch {
                        busy = true
                        try { loadBytes(bytes, passwordName, pwd) } finally { busy = false }
                    }
                }) { Text("Unlock") }
            },
            dismissButton = { TextButton(onClick = { passwordBytes = null; passwordError = "" }) { Text("Cancel") } })
    }
    val ed = editor
    if (dialog == "export" && ed != null) {
        AlertDialog(onDismissRequest = { dialog = "" },
            title = { Text("Export PDF") },
            text = {
                Column(Modifier.verticalScroll(rememberScrollState())) {
                    ActionButton("Save to ${destinationLabel()}", primary = true, enabled = !busy) { exportPdf("save") }
                    ActionButton("Share PDF", enabled = !busy) { exportPdf("share") }
                    ActionButton("Export all pages as images", enabled = !busy) { exportPdf("images") }
                    Spacer(Modifier.height(10.dp))
                    HorizontalDivider()
                    Spacer(Modifier.height(10.dp))
                    if (input?.hasForm == true) return@Column
                    Text("Searchable / compressed copy", style = MaterialTheme.typography.titleSmall)
                    LabeledSlider("Resolution", rasterMax, 900f..3000f, { rasterMax = it }, "${rasterMax.roundToInt()} px")
                    LabeledSlider("JPEG quality", rasterQuality, 35f..95f, { rasterQuality = it }, "${rasterQuality.roundToInt()}")
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Checkbox(rasterOcr, { rasterOcr = it }); Text("Run offline OCR and add searchable text")
                    }
                    Row {
                        ActionButton(if (rasterOcr) "Save searchable" else "Save compressed", enabled = !busy) { rasterizeExport("save") }
                        ActionButton("Share", enabled = !busy) { rasterizeExport("share") }
                    }
                }
            },
            confirmButton = { TextButton(onClick = { dialog = "" }) { Text("Close") } })
    }
    if (dialog == "overlays" && ed != null) {
        AlertDialog(onDismissRequest = { dialog = "" },
            title = { Text("Overlays · page ${page + 1}") },
            text = {
                Column(Modifier.verticalScroll(rememberScrollState())) {
                    PdfPlacement(preview,placement) { placement = it }
                    OutlinedTextField(textInput, { textInput = it.take(1000) }, label = { Text("Text") }, maxLines = 3)
                    LabeledSlider("Font size", textSize, 8f..96f, { textSize = it }, "${textSize.roundToInt()} pt")
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        ActionButton("Add text", primary = true) {
                            checkpoint(); ed.addTextOverlay(page, textInput, placement.left, placement.top, textSize)
                            textInput = ""; revision++; dialog = ""
                        }
                    }
                    ActionButton("Watermark all pages", enabled = textInput.isNotBlank()) {
                        checkpoint(); ed.addWatermark(textInput, fontSize = textSize.coerceAtLeast(28f))
                        textInput = ""; revision++; dialog = ""
                    }
                    Spacer(Modifier.height(6.dp))
                    HorizontalDivider()
                    ActionButton("Choose image overlay") { imageAsPage = false; pickImage.launch(arrayOf("image/*")) }
                    Text("Visual signature", style = MaterialTheme.typography.titleSmall, modifier = Modifier.padding(top = 8.dp))
                    StrokePad(signatureStrokes, Color(0xFF111827))
                    Row {
                        ActionButton("Clear") { signatureStrokes.clear() }
                        ActionButton("Sign page ${page + 1}", primary = true, enabled = signatureStrokes.isNotEmpty() && signatureStrokes.sumOf { it.size } <= 20000) {
                            checkpoint(); ed.addSignature(page, placement.place(signatureStrokes))
                            signatureStrokes.clear(); revision++; dialog = ""
                        }
                    }
                    Text("Drawn signatures are visual only, not cryptographic certificates.",
                        style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                }
            },
            confirmButton = { TextButton(onClick = { dialog = "" }) { Text("Close") } })
    }
    if (dialog == "annotations" && ed != null) {
        AlertDialog(onDismissRequest = { dialog = "" },
            title = { Text("Annotations · page ${page + 1}") },
            text = {
                Column(Modifier.verticalScroll(rememberScrollState())) {
                    PdfPlacement(preview,placement) { placement = it }
                    OutlinedTextField(noteInput, { noteInput = it.take(4000) },
                        label = { Text("Note / comment text") }, maxLines = 3)
                    Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                        ActionButton("Sticky note", primary = true, enabled = noteInput.isNotBlank()) {
                            checkpoint(); ed.addStickyNote(page, placement.left, placement.top, noteInput, author = "PRISM")
                            noteInput = ""; revision++; dialog = ""
                        }
                        ActionButton("Free text", enabled = noteInput.isNotBlank()) {
                            checkpoint(); ed.addFreeText(page, placement.left, placement.top, placement.right, placement.bottom, noteInput, 13f)
                            noteInput = ""; revision++; dialog = ""
                        }
                    }
                    ActionButton("Highlight selection") {
                        checkpoint(); ed.addHighlight(page, placement.left, placement.top, placement.right, placement.bottom, contents = noteInput)
                        revision++; dialog = ""
                    }
                    Text("Ink annotation", style = MaterialTheme.typography.titleSmall, modifier = Modifier.padding(top = 8.dp))
                    StrokePad(inkStrokes, Color(0xFFED3346))
                    Row {
                        ActionButton("Clear") { inkStrokes.clear() }
                        ActionButton("Add ink", primary = true, enabled = inkStrokes.isNotEmpty() && inkStrokes.sumOf { it.size } <= 20000) {
                            checkpoint(); ed.addInk(page, placement.place(inkStrokes), contents = noteInput)
                            inkStrokes.clear(); noteInput = ""; revision++; dialog = ""
                        }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        ActionButton("Clear overlays") {
                            checkpoint(); ed.clearOverlays(page); revision++; dialog = ""
                        }
                        ActionButton("Clear annotations") {
                            checkpoint(); ed.clearAnnotations(page); revision++; dialog = ""
                        }
                    }
                }
            },
            confirmButton = { TextButton(onClick = { dialog = "" }) { Text("Close") } })
    }
    if (dialog == "meta" && ed != null) {
        AlertDialog(onDismissRequest = { dialog = "" },
            title = { Text("Metadata & bookmarks") },
            text = {
                Column(Modifier.verticalScroll(rememberScrollState())) {
                    OutlinedTextField(metaTitle, { metaTitle = it.take(200) }, label = { Text("Title") }, singleLine = true)
                    OutlinedTextField(metaAuthor, { metaAuthor = it.take(120) }, label = { Text("Author") }, singleLine = true)
                    OutlinedTextField(metaSubject, { metaSubject = it.take(200) }, label = { Text("Subject") }, singleLine = true)
                    OutlinedTextField(metaKeywords, { metaKeywords = it.take(200) }, label = { Text("Keywords") }, singleLine = true)
                    Spacer(Modifier.height(6.dp))
                    OutlinedTextField(bookmarkInput, { bookmarkInput = it.take(160) },
                        label = { Text("Bookmark title for page ${page + 1}") }, singleLine = true)
                    ActionButton("Add bookmark") {
                        checkpoint(); ed.addBookmark(bookmarkInput, page); revision++
                    }
                }
            },
            confirmButton = {
                TextButton(onClick = {
                    checkpoint()
                    ed.metadata = ed.metadata.copy(title = metaTitle, author = metaAuthor,
                        subject = metaSubject, keywords = metaKeywords)
                    revision++; dialog = ""
                }) { Text("Save") }
            },
            dismissButton = { TextButton(onClick = { dialog = "" }) { Text("Cancel") } })
    }
    if (dialog == "form" && ed != null) {
        val source = requireNotNull(input)
        AlertDialog(onDismissRequest = { dialog = "" }, title = { Text("Fill PDF form") },
            text = {
                Column(Modifier.verticalScroll(rememberScrollState())) {
                    if (source.fields.isEmpty()) Text("No supported writable fields. The original form is preserved.")
                    for (field in source.fields) {
                        val value = formValues[field.name] ?: field.value
                        if (field.choices.isEmpty()) {
                            OutlinedTextField(value, { formValues[field.name] = it.take(16000) },
                                label = { Text(field.name) })
                        } else {
                            Text(field.name)
                            ChipRow {
                                for (choice in field.choices) SmallChip(choice, choice == value) {
                                    formValues[field.name] = choice
                                }
                            }
                        }
                    }
                }
            }, confirmButton = {
                TextButton(enabled = !busy && formValues.isNotEmpty(), onClick = {
                    val changes = formValues.toMap()
                    scope.launch {
                        busy = true
                        try {
                            val filled = withContext(Dispatchers.IO) { PdfExchange.fill(source.plain, changes) }
                            input = source.copy(plain = filled, fields = source.fields.map {
                                it.copy(value = changes[it.name] ?: it.value)
                            })
                            revision++
                            originalRevision = revision
                            formValues.clear()
                            message = "Fields applied. Export to save a copy."
                        } catch (e: Exception) { message = e.message ?: "Could not apply fields" }
                        finally { busy = false; dialog = "" }
                    }
                }) { Text("Apply") }
            }, dismissButton = { TextButton(onClick = { dialog = ""; formValues.clear() }) { Text("Cancel") } })
    }
    if (dialog == "password" && ed != null) {
        fun closeProtection() { dialog = ""; userPassword = ""; ownerPassword = "" }
        AlertDialog(onDismissRequest = { closeProtection() },
            title = { Text("AES-256 protection") },
            text = {
                Column(Modifier.verticalScroll(rememberScrollState())) {
                    Text("Protect a new copy. Remember your password. PRISM does not store it.")
                    OutlinedTextField(userPassword, { userPassword = it.take(127) },
                        label = { Text("Opening password") }, singleLine = true,
                        visualTransformation = androidx.compose.ui.text.input.PasswordVisualTransformation())
                    OutlinedTextField(ownerPassword, { ownerPassword = it.take(127) },
                        label = { Text("Owner password (optional)") }, singleLine = true,
                        visualTransformation = androidx.compose.ui.text.input.PasswordVisualTransformation())
                    ActionButton("Save encrypted PDF", primary = true, enabled = !busy && userPassword.isNotEmpty()) {
                        exportPdf("protect")
                    }
                    if (locked) ActionButton("Save unencrypted copy", enabled = !busy) { exportPdf("unlock") }
                }
            },
            confirmButton = { TextButton(enabled = !busy, onClick = { closeProtection() }) { Text("Close") } })
    }
    if (dialog == "split" && ed != null) {
        AlertDialog(onDismissRequest = { dialog = "" },
            title = { Text("Split & extract") },
            text = {
                Column(Modifier.verticalScroll(rememberScrollState())) {
                    Text("Extract pages or ranges, e.g. 1-3,5. Save as a separate PDF.",
                        style = MaterialTheme.typography.bodySmall)
                    OutlinedTextField(splitRange, { splitRange = it.take(200) },
                        label = { Text("Pages") }, singleLine = true)
                    ActionButton("Extract range to ${destinationLabel()}", primary = true, enabled = !busy && splitRange.isNotBlank()) {
                        val indices = parsePageRange(splitRange, ed.pageCount)
                        if (indices.isEmpty()) { message = "Enter pages such as 1-3,5" }
                        else scope.launch {
                            busy = true
                            try {
                                val bytes = withContext(Dispatchers.IO) {
                                    ed.extract(indices).save(compress = true, removeEncryption = true)
                                }
                                withContext(Dispatchers.IO) {
                                    DocumentImaging.savePdf(context, bytes, safeFileName("${documentName.substringBeforeLast('.')}-extract.pdf"))
                                }
                                message = "Extracted ${indices.size} page${if (indices.size == 1) "" else "s"}"
                                dialog = ""
                            } catch (e: Exception) { message = e.message?.take(120) ?: "Extract failed" }
                            finally { busy = false }
                        }
                    }
                    Spacer(Modifier.height(8.dp))
                    HorizontalDivider()
                    ActionButton("Split after page ${page + 1}: save both halves", enabled = !busy && page + 1 < ed.pageCount) {
                        scope.launch {
                            busy = true
                            try {
                                val first = ed.extract((0..page).toList())
                                val second = ed.extract((page + 1 until ed.pageCount).toList())
                                withContext(Dispatchers.IO) {
                                    DocumentImaging.savePdf(context, first.save(compress = true, removeEncryption = true),
                                        safeFileName("${documentName.substringBeforeLast('.')}-part1.pdf"))
                                    DocumentImaging.savePdf(context, second.save(compress = true, removeEncryption = true),
                                        safeFileName("${documentName.substringBeforeLast('.')}-part2.pdf"))
                                }
                                message = "Saved part 1 (${first.pageCount} pages) and part 2 (${second.pageCount} pages)"
                                dialog = ""
                            } catch (e: Exception) { message = e.message?.take(120) ?: "Split failed" }
                            finally { busy = false }
                        }
                    }
                }
            },
            confirmButton = { TextButton(onClick = { dialog = "" }) { Text("Close") } })
    }
    if (dialog == "raster" && ed != null) {
        AlertDialog(onDismissRequest = { dialog = "" },
            title = { Text("OCR & compression") },
            text = {
                Column(Modifier.verticalScroll(rememberScrollState())) {
                    Text("Rasterize pages into a new JPEG PDF. Enable OCR to add an invisible searchable text layer.",
                        style = MaterialTheme.typography.bodySmall)
                    LabeledSlider("Resolution", rasterMax, 900f..3000f, { rasterMax = it }, "${rasterMax.roundToInt()} px")
                    LabeledSlider("JPEG quality", rasterQuality, 35f..95f, { rasterQuality = it }, "${rasterQuality.roundToInt()}")
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Checkbox(rasterOcr, { rasterOcr = it }); Text("Offline OCR searchable layer")
                    }
                    ActionButton("Save PDF", primary = true, enabled = !busy) { rasterizeExport("save") }
                    ActionButton("Share PDF", enabled = !busy) { rasterizeExport("share") }
                }
            },
            confirmButton = { TextButton(onClick = { dialog = "" }) { Text("Close") } })
    }
    if (busy) {
        Box(Modifier.fillMaxSize().background(Color.Black.copy(alpha = .3f)), contentAlignment = Alignment.Center) {
            CircularProgressIndicator()
        }
    }
}
