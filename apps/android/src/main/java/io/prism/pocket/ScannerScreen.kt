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
import androidx.compose.ui.graphics.Brush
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
    var cornerDrag by remember { mutableStateOf(-1) }
    var cornerEdits by remember { mutableStateOf(DocumentCorners.FULL) }
    var filter by remember { mutableStateOf(DocumentFilter.ORIGINAL) }
    var brightness by remember { mutableFloatStateOf(0f) }
    var contrast by remember { mutableFloatStateOf(1f) }
    var cropLeft by remember { mutableFloatStateOf(0f) }
    var cropTop by remember { mutableFloatStateOf(0f) }
    var cropRight by remember { mutableFloatStateOf(1f) }
    var cropBottom by remember { mutableFloatStateOf(1f) }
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
                message = "Imported ${uris.size} image${if (uris.size == 1) "" else "s"} from gallery"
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
    LaunchedEffect(page?.id, session.updatedAt) {
        val p = page
        if (p == null) { preview = null; return@LaunchedEffect }
        preview = null
        preview = withContext(Dispatchers.IO) {
            runCatching { store.render(session.id, p, 1500) }.getOrNull()
        }
    }
    LaunchedEffect(page?.id) {
        val p = page
        if (p == null) return@LaunchedEffect
        cornerEdits = p.corners
        filter = p.filter
        brightness = p.brightness
        contrast = p.contrast
        cropLeft = p.crop?.left ?: 0f
        cropTop = p.crop?.top ?: 0f
        cropRight = p.crop?.right ?: 1f
        cropBottom = p.crop?.bottom ?: 1f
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
    LaunchedEffect(cornerEdits, page?.id, cornerDrag) {
        val p = page
        if (p == null || cornerDrag >= 0 || p.corners == cornerEdits) return@LaunchedEffect
        runCatching { store.updatePage(session.id, p.id) { it.copy(corners = cornerEdits) } }
            .onSuccess { session = it }
    }

    fun export(action: String) {
        if (session.pages.isEmpty() || busy) return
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
        Box(Modifier.fillMaxSize().background(Color.Black)) {
            CameraScanner(autoCapture, flash,
                onCaptured = { bitmap, corners ->
                    scope.launch {
                        try {
                            val (updated, added) = withContext(Dispatchers.IO) { store.addPage(session.id, bitmap, corners) }
                            bitmap.recycle()
                            session = updated
                            selected = session.pages.indexOfFirst { it.id == added.id }.coerceAtLeast(0)
                            message = "Page ${session.pages.size} captured"
                            reload()
                        } catch (e: Exception) {
                            message = e.message?.take(120) ?: "Could not store captured page"
                        }
                    }
                },
                onError = { message = it })
            Row(Modifier.fillMaxWidth().statusBarsPadding().padding(8.dp), verticalAlignment = Alignment.CenterVertically) {
                TextButton(onClick = { camera = false }) { Text("Close", color = Color.White) }
                Spacer(Modifier.weight(1f))
                TextButton(onClick = { flash = !flash }) { Text(if (flash) "Flash on" else "Flash off", color = Color.White) }
                TextButton(onClick = { autoCapture = !autoCapture }) {
                    Text(if (autoCapture) "Auto on" else "Manual", color = Color.White)
                }
                TextButton(onClick = { gallery.launch(arrayOf("image/*")) }) { Text("Gallery", color = Color.White) }
            }
            MessageBanner(message) { message = "" }
        }
        return
    }

    ToolScreen("Document Scanner", "${session.title} · ${session.pages.size} page${if (session.pages.size == 1) "" else "s"}",
        onBack, actions = {
            if (busy) CircularProgressIndicator(Modifier.size(22.dp), strokeWidth = 2.dp)
            TextButton(enabled = !busy, onClick = { showMeta = true }) { Text("Details") }
            TextButton(enabled = session.pages.isNotEmpty() && !busy, onClick = { showExport = true }) { Text("Export") }
        }) {
        MessageBanner(message) { message = "" }
        ChipRow {
            ActionButton("Camera scan", primary = true) { camera = true }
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
                EmptyState("Start a scan", "Capture pages with the camera, import images from the gallery, then adjust corners, filters and OCR. Everything stays on this device.")
                Spacer(Modifier.height(12.dp))
                GlassCard(Modifier.fillMaxWidth()) {
                    Text("Workflow", style = MaterialTheme.typography.titleMedium)
                    Text("1  Capture or import pages\n2  Auto edge detection + manual corner adjust\n3  Perspective correction, rotate and crop\n4  Original / Grayscale / B&W / Enhanced filters\n5  Offline OCR, searchable PDF, metadata and export",
                        style = MaterialTheme.typography.bodyMedium)
                }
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
            // Preview with manual corner overlay
            val image = preview
            if (image != null) {
                val fitAspect = current.rawWidth.toFloat() / current.rawHeight.coerceAtLeast(1)
                Box(Modifier.fillMaxWidth().heightIn(min = 220.dp, max = 440.dp)
                    .background(Color(0xFF111116), RoundedCornerShape(16.dp))
                    .padding(4.dp)) {
                    Canvas(Modifier.fillMaxSize().pointerInput(current.id, current.rawWidth, current.rawHeight) {
                        detectDragGestures(
                            onDragStart = { pos ->
                                val rect = fitRectForImage(size.width, size.height, current.rawWidth, current.rawHeight)
                                val pts = cornerEdits.points()
                                var best = -1; var bestDist = 56f
                                pts.forEachIndexed { i, p ->
                                    val px = rect.left + p.x * rect.width()
                                    val py = rect.top + p.y * rect.height()
                                    val d = hypot((pos.x - px).toDouble(), (pos.y - py).toDouble()).toFloat()
                                    if (d < bestDist) { bestDist = d; best = i }
                                }
                                cornerDrag = best
                            },
                            onDragEnd = {
                                cornerDrag = -1
                            },
                            onDragCancel = { cornerDrag = -1 }
                        ) { change, drag ->
                            change.consume()
                            val idx = cornerDrag
                            if (idx in 0..3) {
                                val rect = fitRectForImage(size.width, size.height, current.rawWidth, current.rawHeight)
                                val p = cornerEdits.points()[idx]
                                val nx = ((p.x + drag.x / rect.width().coerceAtLeast(1f))).coerceIn(0f, 1f)
                                val ny = ((p.y + drag.y / rect.height().coerceAtLeast(1f))).coerceIn(0f, 1f)
                                cornerEdits = cornerEdits.move(idx, Offset(nx, ny))
                            }
                        }
                    }) {
                        val rect = androidx.compose.ui.geometry.Rect(
                            left = 0f, top = 0f, right = size.width, bottom = size.height)
                        // Fit raw decoded image; overlay corners are relative to the raw capture aspect.
                        val scale = min(size.width / image.width, size.height / image.height)
                        val w = image.width * scale; val h = image.height * scale
                        val ox = (size.width - w) / 2f; val oy = (size.height - h) / 2f
                        drawImage(image.asImageBitmap(), dstOffset = IntOffset(ox.roundToInt(), oy.roundToInt()),
                            dstSize = IntSize(w.roundToInt(), h.roundToInt()))
                        val pts = cornerEdits.points().map { p -> Offset(ox + p.x * w, oy + p.y * h) }
                        val path = Path().apply {
                            moveTo(pts[0].x, pts[0].y)
                            for (i in 1 until pts.size) lineTo(pts[i].x, pts[i].y)
                            close()
                        }
                        drawPath(path, Color(0xFF58E0B5), style = Stroke(width = 4f))
                        drawPath(path, Color.White.copy(alpha = .35f), style = Stroke(width = 1.5f))
                        pts.forEachIndexed { i, p ->
                            drawCircle(if (i == cornerDrag) Color(0xFFFFD037) else Color.White, 12f, p)
                            drawCircle(Color(0xFF161922), 6f, p)
                        }
                    }
                }
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                    Text("Drag the 4 corners to fine-tune edges", style = MaterialTheme.typography.labelSmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant)
                    TextButton(onClick = {
                        cornerEdits = DocumentCorners.FULL
                        store.updatePage(session.id, current.id) { it.copy(corners = DocumentCorners.FULL) }
                            .also { session = it }
                    }) { Text("Reset edges") }
                }
            } else {
                Box(Modifier.fillMaxWidth().height(260.dp), contentAlignment = Alignment.Center) {
                    CircularProgressIndicator()
                }
            }
            // Filters
            Text("Filter", style = MaterialTheme.typography.titleSmall)
            Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                DocumentFilter.entries.forEach { f ->
                    SmallChip(f.label, selected = filter == f) {
                        filter = f; adjustDirty = true
                    }
                }
            }
            LabeledSlider("Brightness", brightness, -100f..100f, { brightness = it; adjustDirty = true },
                "${brightness.roundToInt()}")
            LabeledSlider("Contrast", contrast, .5f..2f, { contrast = it; adjustDirty = true },
                "%.2f".format(contrast))
            // Edit actions
            Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                ActionButton("Rotate") {
                    store.updatePage(session.id, current.id) { it.copy(rotation = (it.rotation + 90) % 360) }
                        .also { session = it }
                }
                ActionButton("Crop") { showCrop = !showCrop }
                ActionButton("Bake crop", enabled = current.crop != null && !busy) {
                    scope.launch {
                        busy = true
                        try {
                            val c = current.crop ?: return@launch
                            session = withContext(Dispatchers.IO) { store.bakeCrop(session.id, current.id, c) }
                            message = "Crop baked into image"
                        } catch (e: Exception) { message = e.message?.take(120) ?: "Crop failed" }
                        finally { busy = false; reload() }
                    }
                }
                ActionButton("Duplicate") { session = store.duplicatePage(session.id, current.id); reload() }
                ActionButton("Move left", enabled = selected > 0) {
                    session = store.reorder(session.id, selected, selected - 1); selected = (selected - 1).coerceAtLeast(0); reload()
                }
                ActionButton("Move right", enabled = selected + 1 < session.pages.size) {
                    session = store.reorder(session.id, selected, selected + 1); selected = (selected + 1).coerceAtMost(session.pages.lastIndex); reload()
                }
                ActionButton("Delete") {
                    session = store.removePage(session.id, current.id); reload()
                }
            }
            if (showCrop) {
                GlassCard(Modifier.fillMaxWidth().padding(vertical = 8.dp)) {
                    Text("Crop (non-destructive)", style = MaterialTheme.typography.titleSmall)
                    LabeledSlider("Left", cropLeft, 0f..0.45f, { cropLeft = it.coerceAtMost(cropRight - .05f) }, "${(cropLeft * 100).roundToInt()}%")
                    LabeledSlider("Top", cropTop, 0f..0.45f, { cropTop = it.coerceAtMost(cropBottom - .05f) }, "${(cropTop * 100).roundToInt()}%")
                    LabeledSlider("Right", cropRight, 0.55f..1f, { cropRight = it.coerceAtLeast(cropLeft + .05f) }, "${(cropRight * 100).roundToInt()}%")
                    LabeledSlider("Bottom", cropBottom, 0.55f..1f, { cropBottom = it.coerceAtLeast(cropTop + .05f) }, "${(cropBottom * 100).roundToInt()}%")
                    Row {
                        ActionButton("Apply preview", primary = true) {
                            store.updatePage(session.id, current.id) {
                                it.copy(crop = RectF(cropLeft, cropTop, cropRight, cropBottom))
                            }.also { session = it }
                        }
                        ActionButton("Clear") {
                            store.updatePage(session.id, current.id) { it.copy(crop = null) }.also { session = it }
                            cropLeft = 0f; cropTop = 0f; cropRight = 1f; cropBottom = 1f
                        }
                    }
                }
            }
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
                    Text("${session.pages.size} pages · searchable PDF · metadata", style = MaterialTheme.typography.labelMedium)
                    LabeledSlider("Resolution", exportMaxDim, 1200f..4000f, { exportMaxDim = it }, "${exportMaxDim.roundToInt()} px")
                    LabeledSlider("JPEG quality", exportQuality, 40f..100f, { exportQuality = it }, "${exportQuality.roundToInt()}")
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Checkbox(searchable, { searchable = it }); Text("Invisible OCR text layer")
                    }
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Checkbox(exportIncludeOcr, { exportIncludeOcr = it }); Text("Recognize missing OCR pages")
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
        Box(Modifier.fillMaxSize().background(Color.Black.copy(alpha = .35f)), contentAlignment = Alignment.Center) {
            CircularProgressIndicator()
        }
    }
}
