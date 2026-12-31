package io.prism.pocket

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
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
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.ByteArrayOutputStream
import kotlin.math.max
import kotlin.math.roundToInt

private data class ImageEditState(
    val rotation: Int = 0,
    val flipH: Boolean = false,
    val flipV: Boolean = false,
    val crop: RectF? = null,
    val filter: DocumentFilter = DocumentFilter.ORIGINAL,
    val brightness: Float = 0f,
    val contrast: Float = 1f,
    val ink: List<List<Offset>> = emptyList()
)

private fun renderEdited(source: Bitmap, state: ImageEditState, maxDim: Int, bakeInk: Boolean): Bitmap {
    var bmp: Bitmap = if (max(source.width, source.height) > maxDim) {
        val s = maxDim.toFloat() / max(source.width, source.height)
        Bitmap.createScaledBitmap(source, (source.width * s).roundToInt().coerceAtLeast(1),
            (source.height * s).roundToInt().coerceAtLeast(1), true)
    } else source.copy(Bitmap.Config.ARGB_8888, false)
    fun swap(next: Bitmap) {
        if (next !== bmp) { val old = bmp; bmp = next; if (old !== source) old.recycle() }
    }
    if (state.rotation != 0) swap(DocumentImaging.rotate(bmp, state.rotation))
    if (state.flipH) swap(DocumentImaging.flip(bmp, true))
    if (state.flipV) swap(DocumentImaging.flip(bmp, false))
    state.crop?.let { c ->
        if (c.width() > .02f && c.height() > .02f && !(c.left <= .001f && c.top <= .001f && c.right >= .999f && c.bottom >= .999f)) {
            val cropped = DocumentImaging.crop(bmp, c)
            val copy = if (cropped === bmp) bmp.copy(Bitmap.Config.ARGB_8888, false) else cropped
            swap(copy)
        }
    }
    val adjusted = DocumentImaging.applyFilter(bmp, ScanAdjustments(state.filter, state.brightness, state.contrast))
    swap(adjusted)
    if (bakeInk && state.ink.isNotEmpty()) {
        val out = bmp.copy(Bitmap.Config.ARGB_8888, true)
        val canvas = Canvas(out)
        val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = android.graphics.Color.rgb(237, 51, 70)
            style = Paint.Style.STROKE
            strokeWidth = max(3f, minOf(out.width, out.height) / 220f)
            strokeCap = Paint.Cap.ROUND; strokeJoin = Paint.Join.ROUND
        }
        for (stroke in state.ink) {
            if (stroke.isEmpty()) continue
            val pts = stroke.map { Offset(it.x * out.width, it.y * out.height) }
            if (pts.size == 1) { canvas.drawCircle(pts[0].x, pts[0].y, paint.strokeWidth, paint); continue }
            for (i in 1 until pts.size) canvas.drawLine(pts[i - 1].x, pts[i - 1].y, pts[i].x, pts[i].y, paint)
        }
        swap(out)
    }
    if (bmp === source) bmp = source.copy(Bitmap.Config.ARGB_8888, false)
    return bmp
}

@Composable
internal fun ImageEditorScreen(initialUri: Uri?, onBack: () -> Unit) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    var source by remember { mutableStateOf<Bitmap?>(null) }
    var name by remember { mutableStateOf("Image") }
    var savedState by remember { mutableStateOf(ImageEditState()) }
    var state by remember { mutableStateOf(ImageEditState()) }
    var undo by remember { mutableStateOf(listOf<ImageEditState>()) }
    var redo by remember { mutableStateOf(listOf<ImageEditState>()) }
    var preview by remember { mutableStateOf<Bitmap?>(null) }
    var message by remember { mutableStateOf("") }
    var busy by remember { mutableStateOf(false) }
    var showCrop by remember { mutableStateOf(false) }
    var inkMode by remember { mutableStateOf(false) }
    var activeStroke by remember { mutableStateOf(emptyList<Offset>()) }
    var dialog by remember { mutableStateOf("") }
    var quality by remember { mutableFloatStateOf(92f) }
    var maxDim by remember { mutableFloatStateOf(2400f) }
    var cropL by remember { mutableFloatStateOf(0f) }
    var cropT by remember { mutableFloatStateOf(0f) }
    var cropR by remember { mutableFloatStateOf(1f) }
    var cropB by remember { mutableFloatStateOf(1f) }

    fun applyState(next: ImageEditState, pushHistory: Boolean = true) {
        if (pushHistory) {
            undo = (undo + state).takeLast(24)
            redo = emptyList()
        }
        state = next
    }
    fun load(uri: Uri) {
        scope.launch {
            busy = true
            try {
                val (bmp, label) = withContext(Dispatchers.IO) {
                    val b = DocumentImaging.decode(context.contentResolver, uri, 3000)
                    val n = context.contentResolver.query(uri, arrayOf(android.provider.OpenableColumns.DISPLAY_NAME),
                        null, null, null)?.use { c -> if (c.moveToFirst()) c.getString(0) else null } ?: "Image.jpg"
                    b to n
                }
                source = bmp
                name = label
                state = ImageEditState(); savedState = state
                undo = emptyList(); redo = emptyList()
                message = "Loaded $label"
            } catch (e: Exception) {
                message = e.message?.take(140) ?: "Could not open this image"
            } finally { busy = false }
        }
    }
    val choose = rememberLauncherForActivityResult(OpenDocument()) { uri -> if (uri != null) load(uri) }
    val pickOverlay = rememberLauncherForActivityResult(OpenDocument()) { uri -> if (uri != null) load(uri) }
    LaunchedEffect(Unit) { if (initialUri != null) load(initialUri) }
    LaunchedEffect(source, state) {
        val src = source ?: run { preview = null; return@LaunchedEffect }
        preview = withContext(Dispatchers.IO) {
            runCatching { renderEdited(src, state, 1500, bakeInk = false) }.getOrNull()
        }
    }
    fun outputBytes(png: Boolean): ByteArray {
        val src = source ?: error("Open an image first")
        val bmp = renderEdited(src, state, maxDim.roundToInt(), bakeInk = true)
        try {
            return if (png) DocumentImaging.png(bmp) else DocumentImaging.jpeg(bmp, quality.roundToInt())
        } finally { bmp.recycle() }
    }
    fun export(png: Boolean, share: Boolean) {
        if (busy) return
        scope.launch {
            busy = true
            try {
                val bytes = withContext(Dispatchers.IO) { outputBytes(png) }
                val ext = if (png) "png" else "jpg"
                val mime = if (png) "image/png" else "image/jpeg"
                val outName = safeFileName(name.substringBeforeLast('.') + "-edited.$ext")
                if (share) {
                    val uri = shareBytes(context, bytes, outName, mime)
                    launchShare(context, uri, mime, "Share image")
                } else {
                    withContext(Dispatchers.IO) { saveToDownloads(context, bytes, outName, mime) }
                    savedState = state
                    message = "Saved $outName to ${destinationLabel()}"
                }
                dialog = ""
            } catch (e: Exception) { message = e.message?.take(140) ?: "Export failed" }
            finally { busy = false }
        }
    }
    val guard = rememberEditGuard(savedState != state, busy)
    BackHandler { guard(onBack) }
    ToolScreen("Image Editor", if (source == null) "Open an image" else name, { guard(onBack) }, actions = {
        if (busy) CircularProgressIndicator(Modifier.size(22.dp), strokeWidth = 2.dp)
        TextButton(onClick = { guard { choose.launch(arrayOf("image/*")) } }) { Text("Open") }
        TextButton(enabled = source != null && undo.isNotEmpty(), onClick = {
            redo = (redo + state).takeLast(24); state = undo.last(); undo = undo.dropLast(1)
        }) { Text("Undo") }
        TextButton(enabled = source != null && redo.isNotEmpty(), onClick = {
            undo = (undo + state).takeLast(24); state = redo.last(); redo = redo.dropLast(1)
        }) { Text("Redo") }
        TextButton(enabled = source != null && !busy, onClick = { dialog = "save" }) { Text("Export") }
    }) {
        MessageBanner(message) { message = "" }
        val src = source
        if (src == null) {
            Column(Modifier.fillMaxWidth().weight(1f).verticalScroll(rememberScrollState()).padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp)) {
                EmptyState("Image editor", "Crop, rotate, flip, adjust brightness/contrast, apply document/enhanced filters, draw ink, then export JPEG or PNG.")
                ActionButton("Open image", primary = true) { choose.launch(arrayOf("image/*")) }
            }
            return@ToolScreen
        }
        Column(Modifier.fillMaxWidth().weight(1f).verticalScroll(rememberScrollState()).padding(horizontal = 12.dp)) {
            val bmp = preview
            if (bmp != null) {
                val ratio = bmp.width.toFloat() / bmp.height.coerceAtLeast(1)
                Box(Modifier.fillMaxWidth().heightIn(max = 420.dp), contentAlignment = Alignment.Center) {
                    Box(Modifier.aspectRatio(ratio).fillMaxWidth()) {
                        Image(bmp.asImageBitmap(), "Edited image", Modifier.fillMaxSize(), contentScale = ContentScale.Fit)
                        Canvas(Modifier.fillMaxSize().pointerInput(inkMode, bmp.width, bmp.height) {
                            if (!inkMode) return@pointerInput
                            detectDragGestures(
                                onDragStart = { pos ->
                                    activeStroke = listOf(Offset((pos.x / size.width).coerceIn(0f, 1f),
                                        (pos.y / size.height).coerceIn(0f, 1f)))
                                },
                                onDrag = { change, _ ->
                                    change.consume()
                                    val p = change.position
                                    activeStroke = activeStroke + Offset((p.x / size.width).coerceIn(0f, 1f),
                                        (p.y / size.height).coerceIn(0f, 1f))
                                },
                                onDragEnd = {
                                    if (activeStroke.isNotEmpty()) {
                                        applyState(state.copy(ink = state.ink + listOf(activeStroke)))
                                    }
                                    activeStroke = emptyList()
                                },
                                onDragCancel = { activeStroke = emptyList() }
                            )
                        }) {
                            fun draw(stroke: List<Offset>) {
                                if (stroke.isEmpty()) return
                                val pts = stroke.map { Offset(it.x * size.width, it.y * size.height) }
                                if (pts.size == 1) { drawCircle(Color(0xFFED3346), 3f, pts[0]); return }
                                val path = Path().apply {
                                    moveTo(pts[0].x, pts[0].y)
                                    for (i in 1 until pts.size) lineTo(pts[i].x, pts[i].y)
                                }
                                drawPath(path, Color(0xFFED3346), style = Stroke(4f, cap = StrokeCap.Round, join = StrokeJoin.Round))
                            }
                            state.ink.forEach { draw(it) }
                            draw(activeStroke)
                        }
                    }
                }
            } else {
                Box(Modifier.fillMaxWidth().height(260.dp), contentAlignment = Alignment.Center) { CircularProgressIndicator() }
            }
            Text("Live preview · ${src.width}×${src.height} source", style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant)
            ChipRow {
                ActionButton("Rotate") { applyState(state.copy(rotation = (state.rotation + 90) % 360)) }
                ActionButton("Flip H") { applyState(state.copy(flipH = !state.flipH)) }
                ActionButton("Flip V") { applyState(state.copy(flipV = !state.flipV)) }
                ActionButton("Crop") {
                    cropL = state.crop?.left ?: 0f; cropT = state.crop?.top ?: 0f
                    cropR = state.crop?.right ?: 1f; cropB = state.crop?.bottom ?: 1f
                    showCrop = !showCrop
                }
                ActionButton(if (inkMode) "Ink: on" else "Ink") { inkMode = !inkMode }
                ActionButton("Clear ink", enabled = state.ink.isNotEmpty()) { applyState(state.copy(ink = emptyList())) }
            }
            if (showCrop) {
                GlassCard(Modifier.fillMaxWidth().padding(vertical = 8.dp)) {
                    Text("Crop", style = MaterialTheme.typography.titleSmall)
                    LabeledSlider("Left", cropL, 0f..0.45f, { cropL = it.coerceAtMost(cropR - .05f) }, "${(cropL * 100).roundToInt()}%")
                    LabeledSlider("Top", cropT, 0f..0.45f, { cropT = it.coerceAtMost(cropB - .05f) }, "${(cropT * 100).roundToInt()}%")
                    LabeledSlider("Right", cropR, 0.55f..1f, { cropR = it.coerceAtLeast(cropL + .05f) }, "${(cropR * 100).roundToInt()}%")
                    LabeledSlider("Bottom", cropB, 0.55f..1f, { cropB = it.coerceAtLeast(cropT + .05f) }, "${(cropB * 100).roundToInt()}%")
                    Row {
                        ActionButton("Apply crop", primary = true) {
                            applyState(state.copy(crop = RectF(cropL, cropT, cropR, cropB)))
                            showCrop = false
                        }
                        ActionButton("Clear crop") { applyState(state.copy(crop = null)); showCrop = false }
                    }
                }
            }
            Text("Filter", style = MaterialTheme.typography.titleSmall)
            Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                for (f in DocumentFilter.entries) {
                    SmallChip(f.label, state.filter == f) { applyState(state.copy(filter = f)) }
                }
            }
            LabeledSlider("Brightness", state.brightness, -100f..100f,
                { applyState(state.copy(brightness = it)) }, "${state.brightness.roundToInt()}")
            LabeledSlider("Contrast", state.contrast, .5f..2f,
                { applyState(state.copy(contrast = it)) }, "%.2f".format(state.contrast))
            Spacer(Modifier.height(20.dp))
        }
    }
    if (dialog == "save") {
        AlertDialog(onDismissRequest = { dialog = "" },
            title = { Text("Export image") },
            text = {
                Column {
                    LabeledSlider("Max dimension", maxDim, 800f..4000f, { maxDim = it }, "${maxDim.roundToInt()} px")
                    LabeledSlider("JPEG quality", quality, 40f..100f, { quality = it }, "${quality.roundToInt()}")
                    Text("Ink, crop, rotation, filters and adjustments are baked into the exported file.",
                        style = MaterialTheme.typography.labelSmall)
                    ActionButton("Save JPEG", primary = true, enabled = !busy, onClick = { dialog = "save-jpg"; export(false, false) })
                    ActionButton("Save PNG", enabled = !busy, onClick = { dialog = "save-png"; export(true, false) })
                    ActionButton("Share JPEG", enabled = !busy, onClick = { dialog = "save-jpg"; export(false, true) })
                }
            },
            confirmButton = { TextButton(onClick = { dialog = "" }) { Text("Close") } })
    }
    if (busy) {
        Box(Modifier.fillMaxSize().background(Color.Black.copy(alpha = .25f)), contentAlignment = Alignment.Center) {
            CircularProgressIndicator()
        }
    }
}
