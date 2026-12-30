package io.prism.pocket

import android.content.SharedPreferences
import android.graphics.Bitmap
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.gestures.detectTransformGestures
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

private data class Mark(val highlight: Boolean, val points: List<Offset>)

// Keep markup local. Scope each layer to the grant, page and a small preview fingerprint.
private fun layerKey(source: String, page: Int, image: Bitmap): String {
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

private fun loadMarks(store: SharedPreferences, key: String): List<Mark> {
    val rows = JSONArray(store.getString(key, "[]"))
    return List(rows.length()) { index ->
        val row = rows.getJSONArray(index)
        Mark(row.getBoolean(0), (1 until row.length() step 2).map {
            Offset(row.getInt(it) / 10000f, row.getInt(it + 1) / 10000f)
        })
    }
}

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
    val key = remember(bitmap, page) { bitmap?.let { layerKey(source, page, it) } }
    val marks = remember(key) { mutableStateListOf<Mark>().apply {
        if (key != null) addAll(loadMarks(store, key))
    } }
    val redo = remember(key) { mutableStateListOf<Mark>() }
    val draft = remember(key) { mutableStateListOf<Offset>() }
    var controls by remember { mutableStateOf(false) }
    var draw by remember { mutableStateOf(false) }
    var highlight by remember { mutableStateOf(false) }
    var transform by remember(source, page) { mutableStateOf(ReaderTransform()) }
    val full = marks.sumOf { it.points.size } >= 8192
    val colors = MaterialTheme.colorScheme
    BackHandler { if (draw) draw = false else exit() }
    Box(Modifier.fillMaxSize().background(colors.surface).clipToBounds()) {
        if (bitmap != null && key != null) {
            val ratio = bitmap.width.toFloat() / bitmap.height
            // Gestures stay on the fixed viewport; only the fitted image and its ink transform.
            BoxWithConstraints(Modifier.fillMaxSize().pointerInput(source, page, draw, ratio) {
                if (!draw) detectTransformGestures { center, pan, scale, _ ->
                    transform = transformReader(transform, size.width.toFloat(), size.height.toFloat(), ratio,
                        center.x, center.y, pan.x, pan.y, scale)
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
                    translationX = transform.x
                    translationY = transform.y
                }.clipToBounds()) {
                    Image(bitmap.asImageBitmap(), name, Modifier.fillMaxSize())
                    Canvas(Modifier.matchParentSize().pointerInput(key, draw, highlight, full) {
                        if (!draw || full) return@pointerInput
                        fun sample(p: Offset) {
                            if (draft.size < 2048) draft.add(Offset(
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
                    }
                }
            }
        }
        if (controls || bitmap == null) {
            Surface(Modifier.align(Alignment.BottomCenter).navigationBarsPadding().padding(10.dp),
                shape = RoundedCornerShape(24.dp), color = colors.surfaceVariant.copy(alpha = .97f)) {
                Column(horizontalAlignment = Alignment.CenterHorizontally) {
                    if (full && draw) Text("Page ink limit reached. Undo to continue.")
                    Row(Modifier.horizontalScroll(rememberScrollState()).padding(horizontal = 4.dp),
                        verticalAlignment = Alignment.CenterVertically) {
                        if (draw && key != null) {
                            Tool(if (highlight) "Use pen" else "Highlight") { highlight = !highlight }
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
                                Text("${page + 1} / $pages")
                                Tool("Next", page + 1 < pages) { turn(page + 1) }
                            }
                            Tool("Ink", bitmap != null) { draw = true }
                            Tool("Fit") { transform = ReaderTransform() }
                            Tool("Exit", action = exit)
                        }
                    }
                }
            }
        }
    }
}
