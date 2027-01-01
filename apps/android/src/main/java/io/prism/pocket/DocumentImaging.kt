package io.prism.pocket

import android.content.ContentResolver
import android.content.ContentValues
import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Matrix
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RectF
import android.media.ExifInterface
import android.net.Uri
import android.os.Build
import android.os.Environment
import android.provider.MediaStore
import androidx.compose.ui.geometry.Offset
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.withContext
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.InputStream
import kotlin.math.abs
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.hypot
import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt
import kotlin.math.sin

internal enum class DocumentFilter(val label: String) {
    ORIGINAL("Original"),
    GRAYSCALE("Grayscale"),
    BLACK_WHITE("Black & white"),
    ENHANCED("Enhanced")
}

internal data class DocumentCorners(
    val tl: Offset = Offset(0f, 0f),
    val tr: Offset = Offset(1f, 0f),
    val br: Offset = Offset(1f, 1f),
    val bl: Offset = Offset(0f, 1f)
) {
    fun points(): List<Offset> = listOf(tl, tr, br, bl)
    fun move(index: Int, point: Offset): DocumentCorners {
        val p = Offset(point.x.coerceIn(0f, 1f), point.y.coerceIn(0f, 1f))
        return when (index.coerceIn(0, 3)) {
            0 -> copy(tl = p)
            1 -> copy(tr = p)
            2 -> copy(br = p)
            else -> copy(bl = p)
        }
    }
    fun isFull(): Boolean =
        tl.x <= .001f && tl.y <= .001f && tr.x >= .999f && tr.y <= .001f &&
            br.x >= .999f && br.y >= .999f && bl.x <= .001f && bl.y >= .999f

    companion object { val FULL = DocumentCorners() }
}

internal data class DetectedDocument(val corners: DocumentCorners, val confidence: Float)

internal data class ScanAdjustments(
    val filter: DocumentFilter = DocumentFilter.ORIGINAL,
    val brightness: Float = 0f,
    val contrast: Float = 1f
)

/** Bounded image utilities shared by the scanner, PDF toolkit, image editor and Spaces. */
internal object DocumentImaging {
    private const val MAX_BYTES = 64 shl 20
    private const val MAX_PIXELS = 16_000_000

    fun readBounded(input: InputStream, limit: Int = MAX_BYTES): ByteArray {
        val out = ByteArrayOutputStream()
        val buf = ByteArray(65536)
        var total = 0
        while (true) {
            val n = input.read(buf)
            if (n < 0) break
            total += n
            require(total <= limit) { "File is larger than the local 64 MiB safety limit" }
            out.write(buf, 0, n)
        }
        return out.toByteArray()
    }

    fun decode(cr: ContentResolver, uri: Uri, maxDim: Int = 2400): Bitmap {
        val bytes = requireNotNull(cr.openInputStream(uri)) { "File is unavailable" }.use { readBounded(it) }
        return decodeBytes(bytes, maxDim)
    }

    fun decodeBytes(bytes: ByteArray, maxDim: Int = 2400): Bitmap {
        require(bytes.isNotEmpty()) { "Empty image" }
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeByteArray(bytes, 0, bytes.size, bounds)
        require(bounds.outWidth > 0 && bounds.outHeight > 0) { "Unsupported image format" }
        var sample = 1
        while (max(bounds.outWidth, bounds.outHeight) / sample > maxDim.coerceAtLeast(256)) sample *= 2
        val opts = BitmapFactory.Options().apply {
            inSampleSize = sample
            inPreferredConfig = Bitmap.Config.ARGB_8888
        }
        var bitmap = requireNotNull(BitmapFactory.decodeByteArray(bytes, 0, bytes.size, opts)) {
            "Image could not be decoded"
        }
        val orientation = runCatching {
            ExifInterface(bytes.inputStream()).getAttributeInt(
                ExifInterface.TAG_ORIENTATION, ExifInterface.ORIENTATION_NORMAL
            )
        }.getOrDefault(ExifInterface.ORIENTATION_NORMAL)
        bitmap = applyExifOrientation(bitmap, orientation)
        val longest = max(bitmap.width, bitmap.height)
        if (longest > maxDim) {
            val scale = maxDim.toFloat() / longest
            val scaled = Bitmap.createScaledBitmap(
                bitmap, (bitmap.width * scale).roundToInt().coerceAtLeast(1),
                (bitmap.height * scale).roundToInt().coerceAtLeast(1), true
            )
            if (scaled !== bitmap) bitmap.recycle()
            bitmap = scaled
        }
        return bitmap
    }

    private fun applyExifOrientation(bitmap: Bitmap, orientation: Int): Bitmap {
        val matrix = Matrix()
        when (orientation) {
            ExifInterface.ORIENTATION_FLIP_HORIZONTAL -> matrix.setScale(-1f, 1f)
            ExifInterface.ORIENTATION_ROTATE_180 -> matrix.setRotate(180f)
            ExifInterface.ORIENTATION_FLIP_VERTICAL -> matrix.setScale(1f, -1f)
            ExifInterface.ORIENTATION_TRANSPOSE -> { matrix.setRotate(90f); matrix.postScale(-1f, 1f) }
            ExifInterface.ORIENTATION_ROTATE_90 -> matrix.setRotate(90f)
            ExifInterface.ORIENTATION_TRANSVERSE -> { matrix.setRotate(-90f); matrix.postScale(-1f, 1f) }
            ExifInterface.ORIENTATION_ROTATE_270 -> matrix.setRotate(270f)
            else -> return bitmap
        }
        val out = Bitmap.createBitmap(bitmap, 0, 0, bitmap.width, bitmap.height, matrix, true)
        if (out !== bitmap) bitmap.recycle()
        return out
    }

    fun rotate(bitmap: Bitmap, degrees: Int): Bitmap {
        val d = ((degrees % 360) + 360) % 360
        if (d == 0) return bitmap.copy(Bitmap.Config.ARGB_8888, false)
        val matrix = Matrix().apply { postRotate(d.toFloat()) }
        return Bitmap.createBitmap(bitmap, 0, 0, bitmap.width, bitmap.height, matrix, true)
    }

    fun flip(bitmap: Bitmap, horizontal: Boolean): Bitmap {
        val matrix = Matrix().apply {
            if (horizontal) setScale(-1f, 1f) else setScale(1f, -1f)
        }
        return Bitmap.createBitmap(bitmap, 0, 0, bitmap.width, bitmap.height, matrix, true)
    }

    fun crop(bitmap: Bitmap, normalized: RectF): Bitmap {
        val left = (normalized.left.coerceIn(0f, .98f) * bitmap.width).roundToInt()
        val top = (normalized.top.coerceIn(0f, .98f) * bitmap.height).roundToInt()
        val right = (normalized.right.coerceIn(.02f, 1f) * bitmap.width).roundToInt()
        val bottom = (normalized.bottom.coerceIn(.02f, 1f) * bitmap.height).roundToInt()
        val w = (right - left).coerceAtLeast(1).coerceAtMost(bitmap.width - left.coerceAtMost(bitmap.width - 1))
        val h = (bottom - top).coerceAtLeast(1).coerceAtMost(bitmap.height - top.coerceAtMost(bitmap.height - 1))
        return Bitmap.createBitmap(bitmap, left.coerceIn(0, bitmap.width - 1), top.coerceIn(0, bitmap.height - 1), w, h)
    }

    fun warp(bitmap: Bitmap, corners: DocumentCorners): Bitmap {
        if (corners.isFull()) return bitmap.copy(Bitmap.Config.ARGB_8888, false)
        val sw = bitmap.width.toFloat()
        val sh = bitmap.height.toFloat()
        val tl = Offset(corners.tl.x * sw, corners.tl.y * sh)
        val tr = Offset(corners.tr.x * sw, corners.tr.y * sh)
        val br = Offset(corners.br.x * sw, corners.br.y * sh)
        val bl = Offset(corners.bl.x * sw, corners.bl.y * sh)
        val topW = hypot((tr.x - tl.x).toDouble(), (tr.y - tl.y).toDouble())
        val bottomW = hypot((br.x - bl.x).toDouble(), (br.y - bl.y).toDouble())
        val leftH = hypot((bl.x - tl.x).toDouble(), (bl.y - tl.y).toDouble())
        val rightH = hypot((br.x - tr.x).toDouble(), (br.y - tr.y).toDouble())
        var outW = max(topW, bottomW).roundToInt().coerceIn(64, 4096)
        var outH = max(leftH, rightH).roundToInt().coerceIn(64, 4096)
        val pixels = outW.toLong() * outH
        if (pixels > MAX_PIXELS) {
            val s = kotlin.math.sqrt(MAX_PIXELS.toDouble() / pixels)
            outW = (outW * s).roundToInt().coerceAtLeast(64)
            outH = (outH * s).roundToInt().coerceAtLeast(64)
        }
        val out = Bitmap.createBitmap(outW, outH, Bitmap.Config.ARGB_8888)
        val canvas = Canvas(out)
        canvas.drawColor(Color.WHITE)
        val src = floatArrayOf(tl.x, tl.y, tr.x, tr.y, br.x, br.y, bl.x, bl.y)
        val dst = floatArrayOf(0f, 0f, outW.toFloat(), 0f, outW.toFloat(), outH.toFloat(), 0f, outH.toFloat())
        val matrix = Matrix()
        if (!matrix.setPolyToPoly(src, 0, dst, 0, 4)) {
            out.recycle()
            return bitmap.copy(Bitmap.Config.ARGB_8888, false)
        }
        val paint = Paint(Paint.FILTER_BITMAP_FLAG or Paint.ANTI_ALIAS_FLAG or Paint.DITHER_FLAG)
        canvas.drawBitmap(bitmap, matrix, paint)
        return out
    }

    /**
     * Finds the largest document-like region and fits four boundary lines.
     * Confidence is the fraction of the frame the fitted quadrilateral covers.
     */
    fun detectDocumentCorners(bitmap: Bitmap): DetectedDocument? {
        val w = min(192, bitmap.width).coerceAtLeast(16)
        val h = max(16, (bitmap.height.toFloat() * w / bitmap.width).roundToInt())
        val small = Bitmap.createScaledBitmap(bitmap, w, h, false)
        val px = IntArray(w * h)
        small.getPixels(px, 0, w, 0, 0, w, h)
        if (small !== bitmap) small.recycle()
        val lum = ByteArray(w * h)
        val hist = IntArray(256)
        for (i in px.indices) {
            val p = px[i]
            val y = ((p shr 16 and 255) * 77 + (p shr 8 and 255) * 150 + (p and 255) * 29) shr 8
            lum[i] = y.toByte()
            hist[y]++
        }
        val total = w * h
        var sum = 0.0
        for (i in 0..255) sum += i.toDouble() * hist[i]
        var sumB = 0.0
        var wB = 0
        var best = -1.0
        var threshold = 128
        for (t in 0..255) {
            wB += hist[t]
            if (wB == 0) continue
            val wF = total - wB
            if (wF == 0) break
            sumB += t.toDouble() * hist[t]
            val mB = sumB / wB
            val mF = (sum - sumB) / wF
            val between = wB.toDouble() * wF * (mB - mF) * (mB - mF)
            if (between > best) { best = between; threshold = t }
        }
        var border = 0L
        var borderCount = 0
        for (x in 0 until w) {
            border += lum[x].toInt() and 255
            border += lum[(h - 1) * w + x].toInt() and 255
            borderCount += 2
        }
        for (y in 1 until h - 1) {
            border += lum[y * w].toInt() and 255
            border += lum[y * w + w - 1].toInt() and 255
            borderCount += 2
        }
        val borderAvg = border.toDouble() / borderCount.coerceAtLeast(1)
        val docBright = borderAvg < threshold
        val mask = BooleanArray(total)
        var foreground = 0
        for (i in 0 until total) {
            val l = lum[i].toInt() and 255
            val yes = if (docBright) l > threshold else l <= threshold
            mask[i] = yes
            if (yes) foreground++
        }
        val frac = foreground.toDouble() / total
        if (frac < .06 || frac > .97) return null

        // Largest connected foreground component.
        val seen = BooleanArray(total)
        val queue = IntArray(total)
        var bestPixels = 0
        var bestSeed = -1
        for (start in 0 until total) {
            if (!mask[start] || seen[start]) continue
            var head = 0
            var tail = 0
            queue[tail++] = start
            seen[start] = true
            while (head < tail) {
                val cur = queue[head++]
                val cx = cur % w
                val cy = cur / w
                if (cx > 0) { val n = cur - 1; if (mask[n] && !seen[n]) { seen[n] = true; queue[tail++] = n } }
                if (cx + 1 < w) { val n = cur + 1; if (mask[n] && !seen[n]) { seen[n] = true; queue[tail++] = n } }
                if (cy > 0) { val n = cur - w; if (mask[n] && !seen[n]) { seen[n] = true; queue[tail++] = n } }
                if (cy + 1 < h) { val n = cur + w; if (mask[n] && !seen[n]) { seen[n] = true; queue[tail++] = n } }
            }
            if (tail > bestPixels) { bestPixels = tail; bestSeed = start }
        }
        if (bestSeed < 0 || bestPixels < total * .05) return null
        val component = BooleanArray(total)
        run {
            var head = 0
            var tail = 0
            queue[tail++] = bestSeed
            component[bestSeed] = true
            while (head < tail) {
                val cur = queue[head++]
                val cx = cur % w
                val cy = cur / w
                if (cx > 0) { val n = cur - 1; if (mask[n] && !component[n]) { component[n] = true; queue[tail++] = n } }
                if (cx + 1 < w) { val n = cur + 1; if (mask[n] && !component[n]) { component[n] = true; queue[tail++] = n } }
                if (cy > 0) { val n = cur - w; if (mask[n] && !component[n]) { component[n] = true; queue[tail++] = n } }
                if (cy + 1 < h) { val n = cur + w; if (mask[n] && !component[n]) { component[n] = true; queue[tail++] = n } }
            }
        }
        val boundary = ArrayList<Pair<Double, Double>>(bestPixels / 4 + 8)
        for (y in 0 until h) for (x in 0 until w) {
            val i = y * w + x
            if (!component[i]) continue
            val edge = x == 0 || y == 0 || x == w - 1 || y == h - 1 ||
                !component[i - 1] || !component[i + 1] || !component[i - w] || !component[i + w]
            if (edge) boundary.add(x.toDouble() to y.toDouble())
        }
        if (boundary.size < 24) return null
        var minSum = Double.MAX_VALUE; var maxSum = -Double.MAX_VALUE
        var minDiff = Double.MAX_VALUE; var maxDiff = -Double.MAX_VALUE
        var tl = boundary[0]; var br = boundary[0]; var tr = boundary[0]; var bl = boundary[0]
        for ((x, y) in boundary) {
            val s = x + y
            val d = x - y
            if (s < minSum) { minSum = s; tl = x to y }
            if (s > maxSum) { maxSum = s; br = x to y }
            if (d > maxDiff) { maxDiff = d; tr = x to y }
            if (d < minDiff) { minDiff = d; bl = x to y }
        }
        val rough = listOf(tl, tr, br, bl)
        val sides = List(4) { ArrayList<Pair<Double, Double>>() }
        for (p in boundary) {
            var bestSide = -1
            var bestDist = Double.MAX_VALUE
            for (i in 0..3) {
                val a = rough[i]
                val b = rough[(i + 1) % 4]
                val vx = b.first - a.first
                val vy = b.second - a.second
                val len2 = vx * vx + vy * vy
                val t = if (len2 <= 1e-6) 0.0 else
                    (((p.first - a.first) * vx + (p.second - a.second) * vy) / len2).coerceIn(0.0, 1.0)
                val dx = p.first - (a.first + t * vx)
                val dy = p.second - (a.second + t * vy)
                val d = dx * dx + dy * dy
                if (d < bestDist) { bestDist = d; bestSide = i }
            }
            if (bestDist <= 12.0 * 12.0 && bestSide >= 0) sides[bestSide].add(p)
        }
        val lines = sides.map { fitLine(it) }
        val fitted = if (lines.all { it != null }) {
            val top = lines[0]!!; val right = lines[1]!!; val bottom = lines[2]!!; val left = lines[3]!!
            val pTL = intersect(top, left)
            val pTR = intersect(top, right)
            val pBR = intersect(bottom, right)
            val pBL = intersect(bottom, left)
            if (pTL != null && pTR != null && pBR != null && pBL != null)
                listOf(pTL, pTR, pBR, pBL) else rough
        } else rough
        val corners = DocumentCorners(
            Offset((fitted[0].first / (w - 1)).toFloat().coerceIn(0f, 1f),
                (fitted[0].second / (h - 1)).toFloat().coerceIn(0f, 1f)),
            Offset((fitted[1].first / (w - 1)).toFloat().coerceIn(0f, 1f),
                (fitted[1].second / (h - 1)).toFloat().coerceIn(0f, 1f)),
            Offset((fitted[2].first / (w - 1)).toFloat().coerceIn(0f, 1f),
                (fitted[2].second / (h - 1)).toFloat().coerceIn(0f, 1f)),
            Offset((fitted[3].first / (w - 1)).toFloat().coerceIn(0f, 1f),
                (fitted[3].second / (h - 1)).toFloat().coerceIn(0f, 1f))
        )
        val area = quadArea(corners)
        if (area < .05f || !isConvex(corners)) return null
        // Reject collapsed/narrow detections quickly.
        val tlP = corners.tl; val trP = corners.tr; val brP = corners.br; val blP = corners.bl
        val minEdge = min(
            min(hypot((trP.x - tlP.x).toDouble(), (trP.y - tlP.y).toDouble()),
                hypot((brP.x - blP.x).toDouble(), (brP.y - blP.y).toDouble())),
            min(hypot((blP.x - tlP.x).toDouble(), (blP.y - tlP.y).toDouble()),
                hypot((brP.x - trP.x).toDouble(), (brP.y - trP.y).toDouble()))
        )
        if (minEdge < .12) return null
        return DetectedDocument(corners, area.coerceIn(0f, 1f))
    }

    fun detectDocumentCornersFromLuma(data: ByteArray, width: Int, height: Int, rowStride: Int): DetectedDocument? {
        if (width <= 8 || height <= 8 || data.size < (height - 1) * rowStride + width) return null
        val bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888)
        val pixels = IntArray(width * height)
        for (y in 0 until height) {
            val row = y * rowStride
            val out = y * width
            for (x in 0 until width) {
                val l = data[row + x].toInt() and 255
                pixels[out + x] = Color.rgb(l, l, l)
            }
        }
        bitmap.setPixels(pixels, 0, width, 0, 0, width, height)
        val result = detectDocumentCorners(bitmap)
        bitmap.recycle()
        return result
    }

    private data class Line(val a: Double, val b: Double, val c: Double)

    private fun fitLine(points: List<Pair<Double, Double>>): Line? {
        if (points.size < 5) return null
        var mx = 0.0; var my = 0.0
        for ((x, y) in points) { mx += x; my += y }
        mx /= points.size; my /= points.size
        var sxx = 0.0; var syy = 0.0; var sxy = 0.0
        for ((x, y) in points) {
            val dx = x - mx; val dy = y - my
            sxx += dx * dx; syy += dy * dy; sxy += dx * dy
        }
        if (sxx + syy < 1e-3) return null
        val angle = .5 * atan2(2 * sxy, sxx - syy)
        val nx = -sin(angle); val ny = cos(angle)
        return Line(nx, ny, nx * mx + ny * my)
    }

    private fun intersect(a: Line, b: Line): Pair<Double, Double>? {
        val det = a.a * b.b - b.a * a.b
        if (abs(det) < 1e-9) return null
        val x = (a.c * b.b - b.c * a.b) / det
        val y = (a.a * b.c - b.a * a.c) / det
        return x to y
    }

    private fun quadArea(c: DocumentCorners): Float {
        val p = c.points()
        var area = 0f
        for (i in 0..3) {
            val a = p[i]; val b = p[(i + 1) % 4]
            area += a.x * b.y - b.x * a.y
        }
        return abs(area) / 2f
    }

    private fun isConvex(c: DocumentCorners): Boolean {
        val p = c.points()
        var sign = 0
        for (i in 0..3) {
            val a = p[i]; val b = p[(i + 1) % 4]; val d = p[(i + 2) % 4]
            val cross = (b.x - a.x) * (d.y - b.y) - (b.y - a.y) * (d.x - b.x)
            val s = if (cross > 0) 1 else if (cross < 0) -1 else 0
            if (s != 0) {
                if (sign == 0) sign = s else if (s != sign) return false
            }
        }
        return sign != 0
    }

    fun applyFilter(source: Bitmap, adjustments: ScanAdjustments): Bitmap {
        val bmp = if (max(source.width, source.height) > 2400) {
            val s = 2400f / max(source.width, source.height)
            Bitmap.createScaledBitmap(source, (source.width * s).roundToInt().coerceAtLeast(1),
                (source.height * s).roundToInt().coerceAtLeast(1), true)
        } else source.copy(Bitmap.Config.ARGB_8888, false)
        val w = bmp.width
        val h = bmp.height
        if (w <= 0 || h <= 0) return bmp
        val px = IntArray(w * h)
        bmp.getPixels(px, 0, w, 0, 0, w, h)
        val filter = adjustments.filter
        val bright = adjustments.brightness.coerceIn(-100f, 100f) * 2.55f
        val contrast = adjustments.contrast.coerceIn(.5f, 2f)
        if (filter == DocumentFilter.ORIGINAL && bright == 0f && contrast == 1f) return bmp
        val tileSize = 16
        val tw = (w + tileSize - 1) / tileSize
        val th = (h + tileSize - 1) / tileSize
        val tileLum = FloatArray(tw * th)
        val tileCount = IntArray(tw * th)
        for (y in 0 until h) {
            val ty = y / tileSize
            val row = y * w
            for (x in 0 until w) {
                val p = px[row + x]
                val l = ((p shr 16 and 255) * 77 + (p shr 8 and 255) * 150 + (p and 255) * 29) shr 8
                tileLum[ty * tw + x / tileSize] += l
                tileCount[ty * tw + x / tileSize]++
            }
        }
        for (i in tileLum.indices) if (tileCount[i] > 0) tileLum[i] /= tileCount[i]
        fun adjust(v: Float): Int = (((v + bright - 128f) * contrast) + 128f).roundToInt().coerceIn(0, 255)
        for (y in 0 until h) {
            val ty = y / tileSize
            val row = y * w
            for (x in 0 until w) {
                val i = row + x
                val p = px[i]
                val r = p shr 16 and 255
                val g = p shr 8 and 255
                val b = p and 255
                val local = tileLum[ty * tw + x / tileSize]
                val out = when (filter) {
                    DocumentFilter.ORIGINAL -> Color.rgb(adjust(r.toFloat()), adjust(g.toFloat()), adjust(b.toFloat()))
                    DocumentFilter.GRAYSCALE -> {
                        val l = adjust(r * .299f + g * .587f + b * .114f)
                        Color.rgb(l, l, l)
                    }
                    DocumentFilter.BLACK_WHITE -> {
                        val lum = r * .299f + g * .587f + b * .114f
                        val threshold = (((local * .92f + bright) - 128f) * contrast + 128f).coerceIn(42f, 224f)
                        if (lum > threshold) Color.WHITE else Color.BLACK
                    }
                    DocumentFilter.ENHANCED -> {
                        val scale = (238f / max(72f, local)).coerceIn(.85f, 2.1f)
                        val lum = r * .299f + g * .587f + b * .114f
                        // Gently pull saturation toward neutral while lifting shadows.
                        val rr = adjust((lum + (r - lum) * .72f) * scale)
                        val gg = adjust((lum + (g - lum) * .72f) * scale)
                        val bb = adjust((lum + (b - lum) * .72f) * scale)
                        Color.rgb(rr, gg, bb)
                    }
                }
                px[i] = out
            }
        }
        bmp.setPixels(px, 0, w, 0, 0, w, h)
        return bmp
    }

    fun compress(bitmap: Bitmap, maxDim: Int, quality: Int): Bitmap {
        if (max(bitmap.width, bitmap.height) <= maxDim) return bitmap
        val s = maxDim.toFloat() / max(bitmap.width, bitmap.height)
        return Bitmap.createScaledBitmap(bitmap, (bitmap.width * s).roundToInt().coerceAtLeast(1),
            (bitmap.height * s).roundToInt().coerceAtLeast(1), true)
    }

    fun jpeg(bitmap: Bitmap, quality: Int = 88): ByteArray {
        val out = ByteArrayOutputStream()
        require(bitmap.compress(Bitmap.CompressFormat.JPEG, quality.coerceIn(30, 100), out)) {
            "Could not encode image"
        }
        return out.toByteArray()
    }

    fun png(bitmap: Bitmap): ByteArray {
        val out = ByteArrayOutputStream()
        require(bitmap.compress(Bitmap.CompressFormat.PNG, 100, out)) { "Could not encode image" }
        return out.toByteArray()
    }

    private fun openRenderer(context: Context, uri: Uri): android.graphics.pdf.PdfRenderer {
        val fd = context.contentResolver.openFileDescriptor(uri, "r") ?: error("File is unavailable")
        return try { android.graphics.pdf.PdfRenderer(fd) } catch (e: Exception) {
            fd.close()
            throw e
        }
    }

    private fun render(doc: android.graphics.pdf.PdfRenderer, index: Int, maxPixels: Int): Bitmap =
        doc.openPage(index).use { page ->
            val scale = maxPixels.toFloat() / max(page.width, page.height).coerceAtLeast(1)
            val bitmap = Bitmap.createBitmap((page.width * scale).toInt().coerceAtLeast(1),
                (page.height * scale).toInt().coerceAtLeast(1), Bitmap.Config.ARGB_8888)
            try {
                bitmap.eraseColor(Color.WHITE)
                page.render(bitmap, null, null, android.graphics.pdf.PdfRenderer.Page.RENDER_MODE_FOR_DISPLAY)
                bitmap
            } catch (e: Throwable) {
                bitmap.recycle()
                throw e
            }
        }

    fun renderPdfPage(context: Context, uri: Uri, pageIndex: Int, maxPixels: Int = 2200): Pair<Bitmap, Int> =
        openRenderer(context, uri).use { doc ->
            render(doc, pageIndex.coerceIn(0, doc.pageCount - 1), maxPixels) to doc.pageCount
        }

    /** The callback borrows one bitmap. Release each page before decoding the next. */
    suspend fun forEachPdfPage(context: Context, uri: Uri, expected: Int, maxPixels: Int,
                               consume: suspend (Int, Bitmap) -> Unit) {
        openRenderer(context, uri).use { doc ->
            require(doc.pageCount == expected) { "PDF page count changed during export" }
            repeat(expected) { index ->
                currentCoroutineContext().ensureActive()
                val bitmap = render(doc, index, maxPixels)
                try { consume(index, bitmap) } finally { bitmap.recycle() }
            }
        }
    }

    suspend fun renderPdfPageAsync(context: Context, uri: Uri, pageIndex: Int, maxPixels: Int = 1800): Pair<Bitmap, Int> =
        withContext(Dispatchers.IO) { renderPdfPage(context, uri, pageIndex, maxPixels) }

    /** Save image beside Pictures/PRISM or the app external folder on older releases. */
    fun saveImage(context: Context, bitmap: Bitmap, displayName: String, quality: Int = 92): Uri {
        val bytes = jpeg(bitmap, quality)
        return saveBytes(context, bytes, displayName, "image/jpeg", "Pictures/PRISM")
    }

    fun savePdf(context: Context, bytes: ByteArray, displayName: String): Uri =
        saveBytes(context, bytes, displayName, "application/pdf", "Download/PRISM")

    internal fun saveBytes(context: Context, bytes: ByteArray, displayName: String, mime: String,
                          relativePath: String): Uri {
        val safeName = safeFileName(displayName)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            val collection = if (relativePath.startsWith("Pictures/")) MediaStore.Images.Media.EXTERNAL_CONTENT_URI
                else MediaStore.Downloads.EXTERNAL_CONTENT_URI
            val values = ContentValues().apply {
                put(MediaStore.MediaColumns.DISPLAY_NAME, safeName)
                put(MediaStore.MediaColumns.MIME_TYPE, mime)
                put(MediaStore.MediaColumns.RELATIVE_PATH, relativePath)
                put(MediaStore.MediaColumns.IS_PENDING, 1)
            }
            val resolver = context.contentResolver
            val uri = requireNotNull(resolver.insert(collection, values)) { "Storage is unavailable" }
            try {
                requireNotNull(resolver.openOutputStream(uri)).use { it.write(bytes) }
                values.clear()
                values.put(MediaStore.MediaColumns.IS_PENDING, 0)
                check(resolver.update(uri, values, null, null) == 1) { "Could not publish file" }
                return uri
            } catch (e: Exception) {
                runCatching { resolver.delete(uri, null, null) }
                throw e
            }
        }
        // API 28 has no pending Downloads collection. Keep copies accessible in Files.
        val dir = File(context.filesDir, "exports").apply { mkdirs() }
        val stem = safeName.substringBeforeLast('.')
        val suffix = safeName.removePrefix(stem)
        for (n in 0..9999) {
            val file = File(dir, if (n == 0) safeName else "$stem ($n)$suffix")
            if (!file.createNewFile()) continue
            try {
                file.writeBytes(bytes)
                return androidx.core.content.FileProvider.getUriForFile(context, context.packageName + ".files", file)
            } catch (e: Exception) {
                file.delete()
                throw e
            }
        }
        error("Choose another file name")
    }

    fun drawFitted(canvas: Canvas, bitmap: Bitmap, pageWidth: Float, pageHeight: Float, margin: Float) {
        val availW = (pageWidth - margin * 2).coerceAtLeast(1f)
        val availH = (pageHeight - margin * 2).coerceAtLeast(1f)
        val scale = min(availW / bitmap.width, availH / bitmap.height)
        val w = bitmap.width * scale
        val h = bitmap.height * scale
        val left = (pageWidth - w) / 2f
        val top = (pageHeight - h) / 2f
        val dest = RectF(left, top, left + w, top + h)
        val paint = Paint(Paint.FILTER_BITMAP_FLAG or Paint.ANTI_ALIAS_FLAG)
        canvas.drawBitmap(bitmap, null, dest, paint)
    }

    fun fitRect(bitmapWidth: Int, bitmapHeight: Int, pageWidth: Float, pageHeight: Float, margin: Float): RectF {
        val availW = (pageWidth - margin * 2).coerceAtLeast(1f)
        val availH = (pageHeight - margin * 2).coerceAtLeast(1f)
        val scale = min(availW / bitmapWidth, availH / bitmapHeight)
        val w = bitmapWidth * scale
        val h = bitmapHeight * scale
        val left = (pageWidth - w) / 2f
        val top = (pageHeight - h) / 2f
        return RectF(left, top, left + w, top + h)
    }

    fun bitmapWithOverlay(base: Bitmap, draw: (Canvas, Float, Float) -> Unit): Bitmap {
        val out = base.copy(Bitmap.Config.ARGB_8888, true)
        val c = Canvas(out)
        draw(c, out.width.toFloat(), out.height.toFloat())
        return out
    }
}
