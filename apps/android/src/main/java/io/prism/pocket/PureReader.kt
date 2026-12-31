package io.prism.pocket

import android.content.SharedPreferences
import android.graphics.Bitmap
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.gestures.*
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.input.pointer.PointerEventPass
import androidx.compose.animation.core.*
import androidx.compose.animation.*
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.ui.semantics.onClick
import androidx.compose.ui.semantics.semantics
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.*
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.unit.dp
import org.json.JSONArray
import java.security.MessageDigest
import kotlin.math.roundToInt

internal data class Mark(val highlight: Boolean, val points: List<Offset>)

// Keep markup local. Scope each layer to the grant, page and a small preview fingerprint.
internal fun layerKey(source: String, page: Int, image: Bitmap): String {
    val digest = MessageDigest.getInstance("SHA-256")
    digest.update("$source/$page/${image.width}/${image.height}".toByteArray())
    if (image.config != Bitmap.Config.HARDWARE) {
        for (y in 0..15) for (x in 0..15) {
            val pixel = image.getPixel(x * image.width / 16, y * image.height / 16)
            for (shift in 0..24 step 8) digest.update((pixel shr shift).toByte())
        }
    }
    return "marks." + digest.digest().joinToString("") { "%02x".format(it) }
}

internal fun loadMarks(store: SharedPreferences, key: String): List<Mark> {
    val rows = JSONArray(store.getString(key, "[]"))
    return List(rows.length()) { index ->
        val row = rows.getJSONArray(index)
        Mark(row.getBoolean(0), (1 until row.length() step 2).map {
            Offset(row.getInt(it) / 10000f, row.getInt(it + 1) / 10000f)
        })
    }
}

internal fun readerLayer(store: SharedPreferences, source: String, page: Int, image: Bitmap): String =
    store.getString("identity.$source",null)?.let { "paired.$it.${page+1}" } ?: layerKey(source,page,image)

private fun saveMarks(store: SharedPreferences, key: String, marks: List<Mark>) {
    if (marks.isEmpty()) {
        store.edit().remove(key).apply()
        return
    }
    val rows = JSONArray()
    marks.forEach { mark ->
        val row = JSONArray().put(mark.highlight)
        mark.points.forEach {
            row.put((it.x * 10000).roundToInt()).put((it.y * 10000).roundToInt())
        }
        rows.put(row)
    }
    store.edit().putString(key, rows.toString()).apply()
}

@Composable
private fun Tool(label: String, enabled: Boolean = true, action: () -> Unit) {
    TextButton(onClick = action, enabled = enabled, contentPadding = PaddingValues(0.dp),
        modifier = Modifier.widthIn(min = 50.dp).heightIn(min = 48.dp)) {
        Text(label, maxLines = 1)
    }
}

@Composable
internal fun PureReader(
    source: String, name: String, bitmap: Bitmap?, page: Int, pages: Int,
    store: SharedPreferences, turn: (Int) -> Unit, exit: () -> Unit
) {
    val key = remember(source, bitmap, page) { bitmap?.let { readerLayer(store,source,page,it) } }
    LaunchedEffect(key) {
        if (key!=null) store.edit().putString("preview.$source.$page",key).apply()
    }
    val marks = remember(key) { mutableStateListOf<Mark>().apply {
        if (key != null) addAll(loadMarks(store, key))
    } }
    val objects = remember(key) { key?.let { loadObjects(store, it) }.orEmpty() }
    val redo = remember(key) { mutableStateListOf<Mark>() }
    val draft = remember(key) { mutableStateListOf<Offset>() }
    var controls by remember { mutableStateOf(true) }
    var jump by remember { mutableStateOf(false) }
    var offset by remember(page) { mutableFloatStateOf(0f) }
    val slide by animateFloatAsState(offset,
        if (motionAllowed()) spring(.83f, 720f) else androidx.compose.animation.core.snap(), label = "Page drag")
    val bookmarkKey = remember(source) { "bookmarks.$source" }
    var bookmarks by remember(source) {
        mutableStateOf(store.getStringSet(bookmarkKey, emptySet()).orEmpty().toSet())
    }
    val selected = page.toString() in bookmarks
    var draw by remember { mutableStateOf(false) }
    var erase by remember { mutableStateOf(false) }
    var highlight by remember { mutableStateOf(false) }
    var transform by remember(source, page) { mutableStateOf(ReaderTransform()) }
    val full = marks.sumOf { it.points.size } >= 8192
    val colors = MaterialTheme.colorScheme
    BackHandler { if (draw) { draft.clear(); draw = false } else exit() }
    if (jump) {
        var number by remember { mutableStateOf((page + 1).toString()) }
        val target = number.toIntOrNull()?.takeIf { it in 1..pages }
        AlertDialog(onDismissRequest = { jump = false }, title = { Text("Go to page") },
            text = {
                Column {
                    OutlinedTextField(number, { number = it.filter(Char::isDigit).take(7) },
                        singleLine = true, keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                        isError = target == null, label = { Text("Page 1 to $pages") })
                    if (bookmarks.isNotEmpty()) {
                        Text("Bookmarks", Modifier.padding(top = 12.dp), style = MaterialTheme.typography.labelLarge)
                        Row(Modifier.horizontalScroll(rememberScrollState())) {
                            bookmarks.mapNotNull { it.toIntOrNull() }.filter { it in 0 until pages }.sorted().forEach { index ->
                                Tool((index + 1).toString()) { jump = false; turn(index) }
                            }
                        }
                    }
                }
            },
            confirmButton = { TextButton(enabled = target != null, onClick = {
                target?.let { jump = false; turn(it - 1) }
            }) { Text("Go") } },
            dismissButton = { TextButton(onClick = { jump = false }) { Text("Cancel") } })
    }
    Box(Modifier.fillMaxSize().background(colors.surface).clipToBounds()) {
        if (bitmap != null && key != null) {
            val ratio = bitmap.width.toFloat() / bitmap.height
            // Gestures stay on the fixed viewport; only the fitted image and its ink transform.
            BoxWithConstraints(Modifier.fillMaxSize().pointerInput(source, page, draw, ratio) {
                if (!draw) awaitEachGesture {
                    val down = awaitFirstDown(requireUnconsumed = false)
                    var pan = Offset.Zero
                    var pinch = transform.zoom > 1.01f
                    var moved = false
                    var released = false
                    do {
                        val event = awaitPointerEvent(PointerEventPass.Main)
                        if (event.changes.size > 1) {
                            pinch = true
                            offset = 0f
                        }
                        val delta = event.calculatePan()
                        val zoom = event.calculateZoom()
                        pan += delta
                        if (pan.getDistance() > viewConfiguration.touchSlop || zoom != 1f) moved = true
                        if (moved && event.changes.any { it.pressed }) {
                            val center = event.calculateCentroid(useCurrent = false)
                            if (pinch) {
                                transform = transformReader(transform, size.width.toFloat(), size.height.toFloat(),
                                    ratio, center.x, center.y, delta.x, delta.y, zoom)
                            } else if (pages > 1 && kotlin.math.abs(pan.x) > kotlin.math.abs(pan.y)) {
                                val edge = (pan.x > 0 && page == 0) || (pan.x < 0 && page == pages - 1)
                                offset = pan.x * if (edge) .12f else .62f
                            }
                            event.changes.forEach { it.consume() }
                        }
                        released = event.changes.any { it.id == down.id && it.previousPressed && !it.pressed }
                    } while (event.changes.any { it.pressed })
                    offset = 0f
                    if (released && moved && !pinch) {
                        val next = pageAfterDrag(page, pages, size.width.toFloat(), pan.x, pan.y)
                        if (next != page) turn(next)
                    }
                }
            }.pointerInput(source, page, draw, ratio) {
                if (!draw) detectTapGestures(onTap = { controls = !controls }, onDoubleTap = { center ->
                    val target = if (transform.zoom > 1.1f) 1f else 2.5f
                    transform = transformReader(transform, size.width.toFloat(), size.height.toFloat(), ratio,
                        center.x, center.y, 0f, 0f, target / transform.zoom)
                })
            }.semantics {
                if (!draw) onClick(label = "Toggle reading controls") { controls = !controls; true }
            }, contentAlignment = Alignment.Center) {
                val fitWidth = minOf(maxWidth, maxHeight * ratio)
                Box(Modifier.width(fitWidth).height(fitWidth / ratio).graphicsLayer {
                    scaleX = transform.zoom
                    scaleY = transform.zoom
                    translationX = transform.x + slide
                    translationY = transform.y
                }.clipToBounds()) {
                    Image(bitmap.asImageBitmap(), name, Modifier.fillMaxSize())
                    Canvas(Modifier.matchParentSize().pointerInput(key, draw, highlight, erase, full) {
                        if (!draw) return@pointerInput
                        if (erase) {
                            detectTapGestures { tap ->
                                val radius = 12.dp.toPx() / transform.zoom + size.width * .002f
                                var best = radius
                                var index = -1
                                marks.forEachIndexed { i,mark ->
                                    mark.points.zipWithNext { a, b ->
                                        val ax = a.x * size.width
                                        val ay = a.y * size.height
                                        val dx = (b.x - a.x) * size.width
                                        val dy = (b.y - a.y) * size.height
                                        val t = (((tap.x-ax)*dx + (tap.y-ay)*dy) /
                                            (dx*dx + dy*dy).coerceAtLeast(.001f)).coerceIn(0f,1f)
                                        val distance = (tap - Offset(ax+t*dx,ay+t*dy)).getDistance()
                                        if (distance <= best) { best = distance; index = i }
                                    }
                                }
                                if (index >= 0) {
                                    redo.clear()
                                    redo.add(marks.removeAt(index))
                                    saveMarks(store, key, marks)
                                }
                            }
                            return@pointerInput
                        }
                        if (full) return@pointerInput
                        fun sample(p: Offset) {
                            if (draft.size < minOf(2048, 8192 - marks.sumOf { it.points.size })) draft.add(Offset(
                                (p.x / size.width).coerceIn(0f, 1f),
                                (p.y / size.height).coerceIn(0f, 1f)))
                        }
                        detectDragGestures(
                            onDragStart = { draft.clear(); sample(it) },
                            onDragCancel = { draft.clear() },
                            onDragEnd = {
                                if (draft.size > 1) {
                                    marks.add(Mark(highlight, draft.toList()))
                                    redo.clear()
                                    saveMarks(store, key, marks)
                                }
                                draft.clear()
                            }
                        ) { change, _ -> change.consume(); sample(change.position) }
                    }) {
                        fun stroke(marker: Boolean, points: List<Offset>) {
                            if (points.size < 2) return
                            val path = Path()
                            points.forEachIndexed { j, point ->
                                val x = point.x * size.width
                                val y = point.y * size.height
                                if (j == 0) path.moveTo(x, y) else path.lineTo(x, y)
                            }
                            drawPath(path, if (marker) Color(0x77ffd037) else Color(0xffed3346),
                                style = Stroke(size.width * if (marker) .024f else .004f,
                                    cap = StrokeCap.Round, join = StrokeJoin.Round))
                        }
                        marks.forEach { stroke(it.highlight, it.points) }
                        stroke(highlight, draft)
                        drawRichMarks(objects)
                    }
                }
            }
        }
        if (bitmap == null) CircularProgressIndicator(Modifier.align(Alignment.Center))
        AnimatedVisibility(visible = controls && !draw, modifier = Modifier.align(Alignment.TopCenter),
            enter = fadeIn() + slideInVertically { -it }, exit = fadeOut() + slideOutVertically { -it }) {
            Surface(Modifier.statusBarsPadding().padding(10.dp).fillMaxWidth(),
                shape = RoundedCornerShape(24.dp), color = colors.surface.copy(alpha = .95f), contentColor = colors.onSurface,
                border = BorderStroke(1.dp, colors.outline.copy(alpha = .32f))) {
                Row(Modifier.padding(horizontal = 8.dp), verticalAlignment = Alignment.CenterVertically) {
                    Tool("Exit", action = exit)
                    Text(name, Modifier.weight(1f).padding(horizontal = 6.dp),
                        maxLines = 1, overflow = TextOverflow.Ellipsis, style = MaterialTheme.typography.titleSmall)
                    if (pages > 0) Tool(if (selected) "Unmark" else "Mark") {
                        bookmarks = if (selected) bookmarks - page.toString() else bookmarks + page.toString()
                        store.edit().putStringSet(bookmarkKey, bookmarks).apply()
                    }
                }
            }
        }
        AnimatedVisibility(visible = controls || bitmap == null, modifier = Modifier.align(Alignment.BottomCenter),
            enter = fadeIn() + slideInVertically { it }, exit = fadeOut() + slideOutVertically { it }) {
            Surface(Modifier.navigationBarsPadding().padding(10.dp),
                shape = RoundedCornerShape(24.dp), color = colors.surface.copy(alpha = .97f), contentColor = colors.onSurface,
                border = BorderStroke(1.dp, colors.outline.copy(alpha = .32f))) {
                Column(horizontalAlignment = Alignment.CenterHorizontally) {
                    if (pages > 1 && !draw) {
                        var target by remember(page) { mutableFloatStateOf(page.toFloat()) }
                        Slider(value = target, onValueChange = { target = it },
                            onValueChangeFinished = { turn(target.roundToInt()) },
                            modifier = Modifier.widthIn(max = 360.dp).fillMaxWidth().padding(horizontal = 18.dp),
                            valueRange = 0f..(pages - 1).toFloat())
                        if (target.roundToInt() != page) Text("Page ${target.roundToInt() + 1}")
                    }
                    if (erase && draw) Text("Tap a stroke to erase it. Redo restores it.")
                    else if (full && draw) Text("Page ink limit reached. Undo to continue.")
                    Row(Modifier.horizontalScroll(rememberScrollState()).padding(horizontal = 4.dp),
                        verticalAlignment = Alignment.CenterVertically) {
                        if (draw && key != null) {
                            Tool(if (highlight) "Use pen" else "Highlight") { erase = false; highlight = !highlight }
                            Tool(if (erase) "Draw" else "Erase") { erase = !erase }
                            Tool("Undo", marks.isNotEmpty()) {
                                redo.add(marks.removeAt(marks.lastIndex))
                                saveMarks(store, key, marks)
                            }
                            Tool("Redo", redo.isNotEmpty()) {
                                marks.add(redo.removeAt(redo.lastIndex))
                                saveMarks(store, key, marks)
                            }
                            Tool("Done") { draw = false }
                        } else {
                            if (pages > 0) {
                                Tool("Prev", page > 0) { turn(page - 1) }
                                Tool("${page + 1} / $pages") { jump = true }
                                Tool("Next", page + 1 < pages) { turn(page + 1) }
                            }
                            Tool("Ink", bitmap != null) { draw = true }
                            Tool("Fit") { transform = ReaderTransform() }
                            if (bitmap == null) Tool("Exit", action = exit)
                        }
                    }
                }
            }
        }
    }
}
