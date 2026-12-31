package io.prism.pocket

import android.content.SharedPreferences
import android.graphics.Paint as APaint
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.nativeCanvas
import androidx.compose.ui.graphics.toArgb
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.max
import kotlin.math.sin
import org.json.JSONArray

// Desktop shapes, notes and highlights arrive read-only on paired pages.
internal data class RichMark(
    val tool: Int, val points: List<Offset>, val color: Int, val width: Int,
    val opacity: Int, val fill: Boolean, val note: String
)

private val richPalette = intArrayOf(
    0xffed3346.toInt(), 0xffffd037.toInt(), 0xff48b8fb.toInt(), 0xff27c78e.toInt(),
    0xff8766ee.toInt(), 0xff161922.toInt(), 0xffffffff.toInt()
)

internal fun loadObjects(store: SharedPreferences, key: String): List<RichMark> {
    val rows = runCatching { JSONArray(store.getString("objects.$key", "[]")) }.getOrNull()
        ?: return emptyList()
    val out = ArrayList<RichMark>()
    for (i in 0 until minOf(rows.length(), 256)) {
        val row = runCatching { rows.getJSONObject(i) }.getOrNull() ?: continue
        val points = runCatching {
            val p = row.getJSONArray("p")
            List(minOf(p.length(), 4096) / 2) { j ->
                Offset(p.getInt(j * 2) / 10000f, p.getInt(j * 2 + 1) / 10000f)
            }
        }.getOrNull() ?: continue
        if (points.isEmpty()) continue
        out.add(RichMark(
            row.optInt("t", 1), points, row.optInt("c", 0), row.optInt("w", 4),
            row.optInt("o", 100), row.optInt("f", 0) != 0, row.optString("n", "").take(2000)
        ))
    }
    return out
}

private fun wrap(line: String, paint: APaint, maxWidth: Float): List<String> {
    if (line.isEmpty()) return listOf("")
    val out = ArrayList<String>()
    val current = StringBuilder()
    for (word in line.split(' ')) {
        if (current.isEmpty()) {
            current.append(word)
            if (paint.measureText(current.toString()) > maxWidth && current.length > 1) {
                val text = current.toString()
                var cut = text.length
                while (cut > 1 && paint.measureText(text, 0, cut) > maxWidth) cut--
                out.add(text.substring(0, cut))
                current.setLength(0)
                current.append(text.substring(cut))
            }
        } else if (paint.measureText("$current $word") <= maxWidth) {
            current.append(' ').append(word)
        } else {
            out.add(current.toString())
            current.setLength(0)
            current.append(word)
        }
        if (out.size >= 24) break
    }
    if (current.isNotEmpty() && out.size < 24) out.add(current.toString())
    return out.ifEmpty { listOf("") }.map { it.take(240) }
}

internal fun DrawScope.drawRichMarks(marks: List<RichMark>) {
    for (m in marks) {
        val base = Color(richPalette[m.color.coerceIn(0, 6)])
        val opacity = m.opacity.coerceIn(10, 100) / 100f
        val color = base.copy(alpha = opacity)
        val width = (size.width * m.width.coerceIn(1, 100) / 1000f).coerceAtLeast(1f)
        val a = Offset(m.points.first().x.coerceIn(0f, 1f) * size.width,
            m.points.first().y.coerceIn(0f, 1f) * size.height)
        val b = Offset(m.points.last().x.coerceIn(0f, 1f) * size.width,
            m.points.last().y.coerceIn(0f, 1f) * size.height)
        when (m.tool) {
            10, 11 -> {
                val left = minOf(a.x, b.x)
                val top = minOf(a.y, b.y)
                val rectSize = Size(kotlin.math.abs(b.x - a.x), kotlin.math.abs(b.y - a.y))
                if (rectSize.width < 0.5f && rectSize.height < 0.5f) continue
                if (m.fill) {
                    val fillColor = base.copy(alpha = opacity * .3f)
                    if (m.tool == 10) drawRect(fillColor, Offset(left, top), rectSize)
                    else drawOval(fillColor, Offset(left, top), rectSize)
                }
                if (m.tool == 10) drawRect(color, Offset(left, top), rectSize, style = Stroke(width))
                else drawOval(color, Offset(left, top), rectSize, style = Stroke(width))
            }
            9 -> {
                drawLine(color, a, b, strokeWidth = width, cap = StrokeCap.Round)
                val angle = atan2((b.y - a.y).toDouble(), (b.x - a.x).toDouble())
                val head = maxOf(9f, 4 * width)
                for (j in intArrayOf(-1, 1)) {
                    val x = b.x - head * cos(angle + j * .52).toFloat()
                    val y = b.y - head * sin(angle + j * .52).toFloat()
                    drawLine(color, b, Offset(x, y), strokeWidth = width, cap = StrokeCap.Round)
                }
            }
            5, 6 -> {
                val y = if (m.tool == 5) max(a.y, b.y) else (a.y + b.y) / 2f
                drawLine(color, Offset(a.x, y), Offset(b.x, y), strokeWidth = width, cap = StrokeCap.Round)
            }
            7, 8 -> {
                val paint = APaint(APaint.ANTI_ALIAS_FLAG).apply {
                    this.color = color.toArgb()
                    textSize = max(10f, size.width * .018f)
                    isFakeBoldText = false
                }
                val maxWidth = maxOf(60f, size.width * .23f)
                val lines = m.note.ifBlank { if (m.tool == 8) "Sticky note" else "Comment" }
                    .split('\n').take(24).flatMap { wrap(it, paint, maxWidth) }.take(24)
                val lineHeight = paint.textSize * 1.2f
                val pad = if (m.tool == 8) 7f else 0f
                if (m.tool == 8) {
                    val w = lines.maxOfOrNull { paint.measureText(it) }?.plus(pad * 2)?.coerceAtMost(maxWidth + 40f)
                        ?: (pad * 2 + 20f)
                    drawRect(Color(0xffffe682).copy(alpha = opacity),
                        Offset(a.x, a.y), Size(w, lineHeight * lines.size + pad * 2))
                }
                var y = a.y + pad + paint.textSize
                for (line in lines) {
                    drawContext.canvas.nativeCanvas.drawText(line, a.x + pad, y, paint)
                    y += lineHeight
                }
            }
        }
    }
}
