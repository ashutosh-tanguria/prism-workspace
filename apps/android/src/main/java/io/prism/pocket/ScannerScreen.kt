package io.prism.pocket

import android.graphics.Bitmap
import android.graphics.RectF
import android.net.Uri
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts.OpenMultipleDocuments
import androidx.compose.foundation.Canvas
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
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.drawscope.rotate
import androidx.compose.foundation.Image
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File
import kotlin.math.hypot
import kotlin.math.min
import kotlin.math.roundToInt

private fun fitRectForImage(sizeW: Int, sizeH: Int, imageW: Int, imageH: Int): RectF {
    val scale = min(sizeW.toFloat() / imageW.coerceAtLeast(1), sizeH.toFloat() / imageH.coerceAtLeast(1))
    val w = imageW * scale
    val h = imageH * scale
    val left = (sizeW - w) / 2f
    val top = (sizeH - h) / 2f
    return RectF(left, top, left + w, top + h)
}

@Composable
internal fun ScannerScreen(
    initialSessionId: String?,
    onBack: () -> Unit,
    onOpenPdf: (ByteArray, String) -> Unit
) {
    val context = LocalContext.current
    val store = remember { ScanStore(context) }
    val scope = rememberCoroutineScope()
    val wireless = remember { Wireless(context) }
    val spaces = remember { SpacesStore(context) }
    var session by remember {
        mutableStateOf(initialSessionId?.let { store.load(it) } ?: store.create())
    }
    var selected by remember { mutableIntStateOf(0) }
    var camera by remember { mutableStateOf(false) }
    var autoCapture by remember { mutableStateOf(false) }
    var flash by remember { mutableStateOf(false) }
    var message by remember { mutableStateOf("") }
    var busy by remember { mutableStateOf(false) }
    var preview by remember { mutableStateOf<Bitmap?>(null) }
    var showMeta by remember { mutableStateOf(false) }
    var showExport by remember { mutableStateOf(false) }
    var showCrop by remember { mutableStateOf(false) }
    var replacing by remember { mutableStateOf<String?>(null) }
    var filter by remember { mutableStateOf(DocumentFilter.ORIGINAL) }
    var brightness by remember { mutableFloatStateOf(0f) }
    var contrast by remember { mutableFloatStateOf(1f) }
    var adjustDirty by remember { mutableStateOf(false) }
    var exportQuality by remember { mutableFloatStateOf(88f) }
    var exportMaxDim by remember { mutableFloatStateOf(2400f) }
    var searchable by remember { mutableStateOf(true) }
    var exportIncludeOcr by remember { mutableStateOf(true) }
    var lastExport by remember { mutableStateOf<File?>(null) }

    val gallery = rememberLauncherForActivityResult(OpenMultipleDocuments()) { uris ->
        if (uris.isNotEmpty()) scope.launch {
            busy = true
            try {
                val current = session
                withContext(Dispatchers.IO) {
                    uris.take(100).forEach { uri ->
                        val bitmap = DocumentImaging.decode(context.contentResolver, uri, 2400)
                        try { store.importBitmap(current.id, bitmap) }
                        finally { bitmap.recycle() }
                    }
                }
                session = store.load(current.id) ?: current
                selected = session.pages.lastIndex.coerceAtLeast(0)
                showCrop = true
                message = ""
            } catch (e: Exception) {
                message = e.message?.take(130) ?: "Could not import selected images"
            } finally { busy = false }
        }
    }

    fun reload(selectLast: Boolean = false) {
        session = store.load(session.id) ?: session
        if (selectLast) selected = session.pages.lastIndex.coerceAtLeast(0)
        selected = selected.coerceIn(0, (session.pages.size - 1).coerceAtLeast(0))
    }

    val page = session.pages.getOrNull(selected)
    LaunchedEffect(page, showCrop) {
        val p = page
        if (p == null) { preview = null; return@LaunchedEffect }
        preview = null
        preview = withContext(Dispatchers.IO) {
            runCatching { if (showCrop) store.rawBitmap(session.id, p, 1500) else store.render(session.id, p, 1500) }
                .onFailure { message = "Cannot preview page. Retake or reset the crop." }.getOrNull()
        }
    }
    LaunchedEffect(page?.id) {
        val p = page
        if (p == null) return@LaunchedEffect
        filter = p.filter
        brightness = p.brightness
        contrast = p.contrast
        adjustDirty = false
    }
    LaunchedEffect(filter, brightness, contrast, page?.id, adjustDirty) {
        if (!adjustDirty || page == null) return@LaunchedEffect
        delay(180)
        val p = page
        runCatching {
            store.updatePage(session.id, p.id) {
                it.copy(filter = filter, brightness = brightness, contrast = contrast)
            }
        }.onSuccess { session = it; adjustDirty = false }
            .onFailure { message = it.message?.take(120) ?: "Could not update adjustments" }
    }
    fun export(action: String) {
        if (session.pages.isEmpty() || busy) return
        showExport = false
        busy = true
        message = "Exporting ${session.pages.size} page${if (session.pages.size == 1) "" else "s"}…"
        scope.launch {
            try {
                val file = withContext(Dispatchers.IO) {
                    store.exportPdfFile(session.id, exportMaxDim.roundToInt().coerceIn(1200, 4000),
                        exportQuality.roundToInt().coerceIn(40, 100),
                        includeOcr = exportIncludeOcr, searchable = searchable)
                }
                lastExport = file
                session = store.load(session.id) ?: session
                when (action) {
                    "save" -> {
                        val uri = withContext(Dispatchers.IO) {
                            DocumentImaging.savePdf(context, file.readBytes(), "PRISM-${safeFileName(session.title)}.pdf")
                        }
                        message = "Saved PDF to ${destinationLabel()}"
                    }
                    "share" -> {
                        val uri = shareBytes(context, file.readBytes(), "PRISM-${safeFileName(session.title)}.pdf", "application/pdf")
                        launchShare(context, uri, "application/pdf", "Share scan")
                        message = "PDF ready to share"
                    }
                    "annotate" -> {
                        onOpenPdf(file.readBytes(), "PRISM-${safeFileName(session.title)}.pdf")
                        message = ""
                    }
                    "sync" -> {
                        if (wireless.code.isEmpty()) {
                            message = "Pair a desktop in Connect first"
                        } else {
                            withContext(Dispatchers.IO) {
                                wireless.queueCopy(file, "PRISM-${safeFileName(session.title)}.pdf")
                                runCatching { wireless.run() }
                            }
                            message = "Queued sync · ${wireless.status}"
                        }
                    }
                    "images" -> {
                        val images = withContext(Dispatchers.IO) { store.exportImages(session.id) }
                        withContext(Dispatchers.IO) {
                            images.take(200).forEachIndexed { i, f ->
                                val bmp = DocumentImaging.decodeBytes(f.readBytes(), 2400)
                                try { DocumentImaging.saveImage(context, bmp, "PRISM-${safeFileName(session.title)}-${i + 1}.jpg") }
                                finally { bmp.recycle() }
                            }
                        }
                        message = "Saved ${images.size} image${if (images.size == 1) "" else "s"} to ${destinationLabel(true)}"
                    }
                }
                showExport = false
            } catch (e: Exception) {
                message = e.message?.take(140) ?: "Could not export the scan"
            } finally { busy = false }
        }
    }

    BackHandler(enabled = camera || showMeta || showCrop || showExport) {
        when {
            camera -> camera = false
            showMeta -> showMeta = false
            showCrop -> showCrop = false
            showExport -> showExport = false
        }
    }
    if (camera) {
        Column(Modifier.fillMaxSize().background(Color.Black).safeDrawingPadding()) {
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                TextButton(onClick = { camera = false }) { Text("✕ Close", color = Color.White) }
                Spacer(Modifier.weight(1f))
                TextButton(onClick = { flash = !flash }) { Text(if (flash) "Flash on" else "Flash off", color = Color.White) }
                TextButton(onClick = { autoCapture = !autoCapture }) {
                    Text(if (autoCapture) "Auto" else "Manual", color = Color.White)
                }
            }
            CameraScanner(autoCapture, flash, onGallery = {
                camera = false
                gallery.launch(arrayOf("image/*"))
            },
                onCaptured = { bitmap, corners ->
                    busy = true
                    camera = false
                    message = "Processing page…"
                    scope.launch {
                        try {
                            val (updated, added) = withContext(Dispatchers.IO) { store.addPage(session.id, bitmap, corners, replaceId = replacing) }
                            session = updated
                            selected = session.pages.indexOfFirst { it.id == added.id }.coerceAtLeast(0)
                            showCrop = true
                            message = ""
                        } catch (e: Exception) {
                            message = e.message?.take(120) ?: "Could not store captured page"
                        } finally { bitmap.recycle(); busy = false }
                    }
                },
                onError = { message = it })
        }
        return
    }
    if (showCrop && page != null) {
        CropEditor(page, preview, onCancel = { showCrop = false },
            onRetake = { replacing = page.id; camera = true },
            onConfirm = { corners, rotation ->
                session = store.updatePage(session.id, page.id) {
                    it.copy(corners = corners, rotation = rotation, crop = null)
                }
                showCrop = false
            })
        return
    }

    ToolScreen("Document Scanner", "${session.title} · ${session.pages.size} page${if (session.pages.size == 1) "" else "s"}",
        onBack, actions = {
            if (busy) CircularProgressIndicator(Modifier.size(22.dp), strokeWidth = 2.dp)
            TextButton(enabled = !busy, onClick = { showMeta = true }) { Text("Details") }
            TextButton(enabled = session.pages.isNotEmpty() && !busy && !adjustDirty, onClick = { showExport = true }) { Text("Export") }
        }) {
        MessageBanner(message) { message = "" }
        ChipRow {
            ActionButton("Camera scan", primary = true) { replacing = null; camera = true }
            ActionButton("Gallery") { gallery.launch(arrayOf("image/*")) }
            ActionButton("OCR all", enabled = session.pages.isNotEmpty() && !busy) {
                scope.launch {
                    busy = true
                    try {
                        val result = withContext(Dispatchers.IO) {
                            store.recognizeAll(session.id) { done, total ->
                                scope.launch { message = "Recognizing page ${done + 1} of $total…" }
                            }
                        }
                        session = result ?: session
                        val recognized=session.pages.count { it.ocr?.text?.isNotBlank()==true }
                        message = "Searchable text on $recognized of ${session.pages.size} pages"
                    } catch (e: Exception) {
                        message = e.message?.take(120) ?: "OCR failed"
                    } finally { busy = false }
                }
            }
            ActionButton("Add to Space", enabled = session.pages.isNotEmpty()) {
                val card = spaces.addScan(spaces.boards().first().id, session)
                message = "Added “${card.title}” to ${spaces.boards().first().name}"
            }
        }
        if (session.pages.isEmpty()) {
            Column(Modifier.fillMaxWidth().weight(1f).verticalScroll(rememberScrollState()).padding(16.dp)) {
                EmptyState("Start a scan", "Use the camera or choose photos from Gallery.")
            }
            return@ToolScreen
        }
        val current = page ?: return@ToolScreen
        // Page strip
        val stripState = rememberScrollState()
        Row(Modifier.fillMaxWidth().horizontalScroll(stripState).padding(horizontal = 12.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
            session.pages.forEachIndexed { index, p ->
                val chosen = index == selected
                Surface(shape = RoundedCornerShape(12.dp), tonalElevation = if (chosen) 4.dp else 0.dp,
                    color = if (chosen) MaterialTheme.colorScheme.primary.copy(alpha = .24f) else MaterialTheme.colorScheme.surface,
                    border = androidx.compose.foundation.BorderStroke(1.dp,
                        if (chosen) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.outline.copy(alpha = .4f)),
                    modifier = Modifier.height(40.dp)) {
                    TextButton(onClick = { selected = index }, contentPadding = PaddingValues(horizontal = 10.dp)) {
                        Text("${index + 1}${if (p.ocr != null) " ✓" else ""}",
                            color = MaterialTheme.colorScheme.onSurface, fontSize = 12.sp)
                    }
                }
            }
        }
        Column(Modifier.fillMaxWidth().weight(1f).verticalScroll(rememberScrollState()).padding(horizontal = 12.dp)) {
            Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                ActionButton("Crop") { showCrop = true }
                ActionButton("Retake") { replacing = current.id; camera = true }
                ActionButton("Rotate") {
                    session = store.updatePage(session.id, current.id) { it.copy(rotation = (it.rotation + 90) % 360) }
                }
                ActionButton("Move left", enabled = selected > 0) {
                    session = store.reorder(session.id, selected, selected - 1); selected--
                }
                ActionButton("Move right", enabled = selected < session.pages.lastIndex) {
                    session = store.reorder(session.id, selected, selected + 1); selected++
                }
                ActionButton("Delete") { session = store.removePage(session.id, current.id); reload() }
                ActionButton("Duplicate") { session = store.duplicatePage(session.id, current.id); reload() }
            }
            Box(Modifier.fillMaxWidth().height(320.dp).background(Color(0xFF111116)), contentAlignment = Alignment.Center) {
                val image = preview
                if (image == null) CircularProgressIndicator()
                else Image(image.asImageBitmap(), "Page ${selected+1}", Modifier.fillMaxSize(), contentScale = ContentScale.Fit)
            }
            // Filters
            Text("Filter", style = MaterialTheme.typography.titleSmall)
            Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                listOf(DocumentFilter.ORIGINAL, DocumentFilter.GRAYSCALE, DocumentFilter.ENHANCED, DocumentFilter.BLACK_WHITE).forEach { f ->
                    SmallChip(if (f == DocumentFilter.ENHANCED) "Document" else f.label, selected = filter == f) {
                        filter = f; adjustDirty = true
                    }
                }
            }
            LabeledSlider("Brightness", brightness, -100f..100f, { brightness = it; adjustDirty = true },
                "${brightness.roundToInt()}")
            LabeledSlider("Contrast", contrast, .5f..2f, { contrast = it; adjustDirty = true },
                "%.2f".format(contrast))
            // OCR
            GlassCard(Modifier.fillMaxWidth().padding(vertical = 8.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text("Offline OCR", style = MaterialTheme.typography.titleSmall)
                        Text(if (current.ocr == null) "No text yet · bundled model, no network" else "Text layer stored with this page",
                            style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                    }
                    ActionButton(if (current.ocr == null) "Recognize" else "Refresh", enabled = !busy) {
                        scope.launch {
                            busy = true
                            try {
                                val result = withContext(Dispatchers.IO) { store.recognizePage(session.id, current.id) }
                                session = store.load(session.id) ?: session
                                message = if (result == null) "No text recognized" else "Recognized ${result.lines.size} lines"
                            } finally { busy = false }
                        }
                    }
                }
                current.ocr?.let { ocr ->
                    var editingLines by remember(current.id,ocr) { mutableStateOf(false) }
                    Row(Modifier.horizontalScroll(rememberScrollState())) {
                        ActionButton("Correct lines",enabled=!busy && ocr.lines.isNotEmpty()) { editingLines=true }
                        ActionButton("Share scan text",enabled=!busy) {
                            runCatching {
                                val text=session.pages.mapIndexed { i,p ->
                                    "Page ${i+1}\n"+(p.ocr?.text ?: "")
                                }.joinToString("\n\n")
                                val uri=shareBytes(context,text.toByteArray(),safeFileName(session.title)+".txt","text/plain")
                                launchShare(context,uri,"text/plain","Share recognized text")
                            }.onFailure { message="Could not share scan text" }
                        }
                    }
                    if (editingLines) {
                        val lines=remember { mutableStateListOf<String>().apply { addAll(ocr.lines.map { it.text }) } }
                        var error by remember { mutableStateOf("") }
                        AlertDialog(onDismissRequest={editingLines=false},title={Text("Correct OCR text")},
                            text={Column {
                                Text("Line positions stay fixed. Recognizing again replaces corrections.")
                                if (error.isNotEmpty()) Text(error)
                                androidx.compose.foundation.lazy.LazyColumn(Modifier.heightIn(max=340.dp)) {
                                    items(lines.size) { i ->
                                        OutlinedTextField(lines[i],{ lines[i]=it.replace('\n',' ') },
                                            label={Text("Line ${i+1}")},modifier=Modifier.fillMaxWidth())
                                    }
                                }
                            }},
                            confirmButton={TextButton(enabled=!busy,onClick={
                                val values=lines.toList()
                                scope.launch {
                                    busy=true
                                    try {
                                        session=withContext(Dispatchers.IO) { store.correctLines(session.id,current,values) }
                                        editingLines=false
                                        message="Search and PDF text updated"
                                    } catch (e:Exception) { error=e.message ?: "Unable to save text" }
                                    finally { busy=false }
                                }
                            }) {Text("Save")}},
                            dismissButton={TextButton(onClick={editingLines=false}) {Text("Cancel")}})
                    }
                    Spacer(Modifier.height(6.dp))
                    Text(ocr.text.ifBlank { "No text found on this page" }, style = MaterialTheme.typography.bodySmall,
                        modifier = Modifier.heightIn(max = 140.dp).verticalScroll(rememberScrollState()))
                }
            }
            Spacer(Modifier.height(24.dp))
        }
    }

    if (showMeta) {
        var title by remember(session.id) { mutableStateOf(session.metadata.title) }
        var author by remember(session.id) { mutableStateOf(session.metadata.author) }
        var subject by remember(session.id) { mutableStateOf(session.metadata.subject) }
        var keywords by remember(session.id) { mutableStateOf(session.metadata.keywords) }
        var tags by remember(session.id) { mutableStateOf(session.tags.joinToString(", ")) }
        AlertDialog(onDismissRequest = { showMeta = false },
            title = { Text("Scan details & PDF metadata") },
            text = {
                Column(Modifier.verticalScroll(rememberScrollState())) {
                    OutlinedTextField(title, { title = it.take(140) }, label = { Text("Title") }, singleLine = true)
                    OutlinedTextField(author, { author = it.take(100) }, label = { Text("Author") }, singleLine = true)
                    OutlinedTextField(subject, { subject = it.take(180) }, label = { Text("Subject") }, singleLine = true)
                    OutlinedTextField(keywords, { keywords = it.take(200) }, label = { Text("Keywords") }, singleLine = true)
                    OutlinedTextField(tags, { tags = it.take(160) }, label = { Text("Search tags") }, singleLine = true)
                }
            },
            confirmButton = {
                TextButton(onClick = {
                    session.title = title.ifBlank { session.title }
                    session.metadata = session.metadata.copy(title = title, author = author, subject = subject,
                        keywords = keywords, creator = "PRISM Pocket Scanner")
                    session.tags = tags.split(',').map { it.trim() }.filter { it.isNotEmpty() }
                    store.save(session)
                    session = store.load(session.id) ?: session
                    showMeta = false
                }) { Text("Save") }
            },
            dismissButton = { TextButton(onClick = { showMeta = false }) { Text("Cancel") } })
    }
    if (showExport) {
        AlertDialog(onDismissRequest = { showExport = false },
            title = { Text("Export scan") },
            text = {
                Column(Modifier.verticalScroll(rememberScrollState())) {
                    Text("${session.pages.size} pages", style = MaterialTheme.typography.labelMedium)
                    LabeledSlider("Resolution", exportMaxDim, 1200f..4000f, { exportMaxDim = it }, "${exportMaxDim.roundToInt()} px")
                    LabeledSlider("JPEG quality", exportQuality, 40f..100f, { exportQuality = it }, "${exportQuality.roundToInt()}")
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Checkbox(searchable, { searchable = it }); Text("Searchable PDF")
                    }
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Checkbox(exportIncludeOcr, { exportIncludeOcr = it }, enabled = searchable); Text("Recognize missing OCR pages")
                    }
                    Spacer(Modifier.height(8.dp))
                    ActionButton("Save PDF", primary = true, enabled = !busy) { export("save") }
                    ActionButton("Share PDF", enabled = !busy) { export("share") }
                    ActionButton("Annotate in PDF Studio", enabled = !busy) { export("annotate") }
                    ActionButton("Send to desktop (sync)", enabled = !busy) { export("sync") }
                    ActionButton("Save all pages as images", enabled = !busy) { export("images") }
                }
            },
            confirmButton = { TextButton(onClick = { showExport = false }) { Text("Close") } })
    }
    if (busy) {
        androidx.compose.ui.window.Dialog(onDismissRequest = {}) {
            CircularProgressIndicator()
        }
    }
}

private fun Offset.quarterTurns(turns: Int): Offset = when (turns % 4) {
    1 -> Offset(1-y, x)
    2 -> Offset(1-x, 1-y)
    3 -> Offset(y, 1-x)
    else -> this
}

@Composable
private fun CropEditor(page: ScanPage, bitmap: Bitmap?, onCancel: () -> Unit, onRetake: () -> Unit,
                       onConfirm: (DocumentCorners, Int) -> Unit) {
    var corners by remember(page.id) { mutableStateOf(page.corners.takeIf { it.valid() } ?: DocumentCorners.FULL) }
    var turns by remember(page.id) { mutableIntStateOf(page.rotation / 90) }
    var drag by remember { mutableIntStateOf(-1) }
    Column(Modifier.fillMaxSize().background(Color(0xFF101219)).safeDrawingPadding()) {
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            TextButton(onClick = onCancel) { Text("Cancel", color = Color.White) }
            Spacer(Modifier.weight(1f))
            Text("Adjust corners", color = Color.White)
            Spacer(Modifier.weight(1f))
            TextButton(onClick = onRetake) { Text("Retake", color = Color.White) }
        }
        if (bitmap == null) Box(Modifier.weight(1f).fillMaxWidth(), contentAlignment = Alignment.Center) {
            CircularProgressIndicator()
        } else {
            val swapped = turns % 2 == 1
            fun bounds(w: Int, h: Int) = fitRectForImage(w, h,
                if (swapped) bitmap.height else bitmap.width, if (swapped) bitmap.width else bitmap.height)
            fun handles(r: RectF) = corners.points().map {
                val p = it.quarterTurns(turns)
                Offset(r.left + p.x*r.width(), r.top + p.y*r.height())
            }
            Canvas(Modifier.weight(1f).fillMaxWidth().padding(18.dp).pointerInput(bitmap, turns) {
                val r = bounds(size.width, size.height)
                var anchor = Offset.Zero
                detectDragGestures(onDragStart = { start ->
                    val pts = handles(r)
                    val nearest = pts.indices.minBy { (pts[it]-start).getDistance() }
                    if ((pts[nearest]-start).getDistance() < 38.dp.toPx()) {
                        drag = nearest
                        anchor = pts[nearest]
                    }
                }, onDragEnd = { drag = -1 }, onDragCancel = { drag = -1 }) { change, delta ->
                    if (drag >= 0) {
                        change.consume()
                        anchor += delta
                        val p = Offset((anchor.x-r.left)/r.width(), (anchor.y-r.top)/r.height())
                        val next = corners.move(drag, p.quarterTurns(4-turns))
                        if (next.valid()) corners = next
                    }
                }
            }) {
                val r = bounds(size.width.toInt(), size.height.toInt())
                val w = if (swapped) r.height() else r.width()
                val h = if (swapped) r.width() else r.height()
                rotate(turns*90f) {
                    drawImage(bitmap.asImageBitmap(), dstOffset = IntOffset((center.x-w/2).roundToInt(), (center.y-h/2).roundToInt()),
                        dstSize = IntSize(w.roundToInt(), h.roundToInt()))
                }
                val pts = handles(r)
                val path = Path().apply {
                    moveTo(pts[0].x, pts[0].y)
                    pts.drop(1).forEach { lineTo(it.x, it.y) }
                    close()
                }
                val mint = Color(0xFF58E0B5)
                drawPath(path, Color.Black.copy(.65f), style = Stroke(4.dp.toPx()))
                drawPath(path, mint, style = Stroke(2.dp.toPx()))
                pts.forEachIndexed { i, p ->
                    drawCircle(Color.Black, 12.dp.toPx(), p)
                    drawCircle(if (drag == i) Color.Yellow else mint, 10.dp.toPx(), p)
                    drawCircle(Color.Black, 3.dp.toPx(), p)
                }
            }
        }
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceEvenly) {
            TextButton(onClick = { corners = DocumentCorners.FULL }) { Text("Reset", color = Color.White) }
            TextButton(onClick = { turns = (turns+1)%4 }) { Text("↻ Rotate", color = Color.White) }
            Button(enabled = bitmap != null, onClick = { onConfirm(corners, turns*90) }) { Text("Confirm") }
        }
    }
}
