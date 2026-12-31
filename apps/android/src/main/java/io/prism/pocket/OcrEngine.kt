package io.prism.pocket

import android.graphics.Bitmap
import android.graphics.Rect
import com.google.mlkit.vision.common.InputImage
import com.google.mlkit.vision.text.Text
import com.google.mlkit.vision.text.TextRecognition
import com.google.mlkit.vision.text.latin.TextRecognizerOptions
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withContext
import java.io.File
import kotlin.coroutines.resume
import kotlin.coroutines.resumeWithException
import kotlin.math.max
import kotlin.math.roundToInt

internal data class OcrLine(
    val text: String,
    val left: Float,
    val top: Float,
    val right: Float,
    val bottom: Float
)

internal data class OcrResult(
    val text: String,
    val lines: List<OcrLine>,
    val imageWidth: Int,
    val imageHeight: Int
) {
    fun toJson(): String = org.json.JSONObject()
        .put("text", text)
        .put("width", imageWidth)
        .put("height", imageHeight)
        .put("lines", org.json.JSONArray().also { arr ->
            lines.forEach { line ->
                arr.put(org.json.JSONObject()
                    .put("t", line.text)
                    .put("l", line.left.toDouble()).put("t0", line.top.toDouble())
                    .put("r", line.right.toDouble()).put("b", line.bottom.toDouble()))
            }
        }).toString()

    companion object {
        fun fromJson(raw: String?): OcrResult? = runCatching {
            if (raw.isNullOrBlank()) return null
            val o = org.json.JSONObject(raw)
            val arr = o.optJSONArray("lines") ?: org.json.JSONArray()
            val lines = ArrayList<OcrLine>(arr.length())
            for (i in 0 until arr.length()) {
                val l = arr.getJSONObject(i)
                lines.add(OcrLine(l.optString("t"), l.optDouble("l", 0.0).toFloat(),
                    l.optDouble("t0", 0.0).toFloat(), l.optDouble("r", 0.0).toFloat(),
                    l.optDouble("b", 0.0).toFloat()))
            }
            OcrResult(o.optString("text"), lines,
                o.optInt("width", 1).coerceAtLeast(1),
                o.optInt("height", 1).coerceAtLeast(1))
        }.getOrNull()
    }
}

/**
 * Offline OCR built on the bundled Latin ML Kit recognizer. The model assets are
 * packaged in the APK, so recognition does not require Google Play Services model
 * downloads or a network connection. Scan sessions retain the OCR sidecar text so
 * universal search and Spaces can find scans after a restart.
 */
internal object OcrEngine {
    private const val MAX_SIDE = 2600

    suspend fun recognize(bitmap: Bitmap): OcrResult = withContext(Dispatchers.Default) {
        val prepared = if (max(bitmap.width, bitmap.height) > MAX_SIDE) {
            val scale = MAX_SIDE.toFloat() / max(bitmap.width, bitmap.height)
            Bitmap.createScaledBitmap(bitmap,
                (bitmap.width * scale).roundToInt().coerceAtLeast(1),
                (bitmap.height * scale).roundToInt().coerceAtLeast(1), true)
        } else bitmap
        try {
            val input = InputImage.fromBitmap(prepared, 0)
            val recognizer = TextRecognition.getClient(TextRecognizerOptions.DEFAULT_OPTIONS)
            val result = try {
                suspendCancellableCoroutine<Text> { cont ->
                    recognizer.process(input)
                        .addOnSuccessListener { if (cont.isActive) cont.resume(it) }
                        .addOnFailureListener { if (cont.isActive) cont.resumeWithException(it) }
                        .addOnCanceledListener { if (cont.isActive) cont.cancel() }
                }
            } finally {
                runCatching { recognizer.close() }
            }
            val lines = ArrayList<OcrLine>()
            val builder = StringBuilder()
            for (block in result.textBlocks) {
                for (line in block.lines) {
                    val box: Rect = line.boundingBox ?: continue
                    val clean = line.text.trim()
                    if (clean.isNotEmpty()) {
                        lines.add(OcrLine(clean, box.left.toFloat(), box.top.toFloat(),
                            box.right.toFloat(), box.bottom.toFloat()))
                        if (builder.isNotEmpty()) builder.append('\n')
                        builder.append(clean)
                    }
                }
            }
            OcrResult(builder.toString(), lines, prepared.width, prepared.height)
        } finally {
            if (prepared !== bitmap) prepared.recycle()
        }
    }

    /** Build invisible, selectable text operators aligned with an image page. */
    fun searchableTextOps(ocr: OcrResult, pageWidth: Float, pageHeight: Float): List<PdfTextOp> {
        if (ocr.lines.isEmpty() || ocr.imageWidth <= 0 || ocr.imageHeight <= 0) return emptyList()
        val sx = pageWidth / ocr.imageWidth
        val sy = pageHeight / ocr.imageHeight
        val out = ArrayList<PdfTextOp>(ocr.lines.size)
        for (line in ocr.lines) {
            val clean = line.text.trim()
            if (clean.isEmpty()) continue
            val h = (line.bottom - line.top).coerceAtLeast(4f) * sy
            val size = (h * 0.78f).coerceIn(4f, 144f)
            val x = line.left * sx
            // Convert from top-left image space to bottom-left PDF space.
            val y = pageHeight - line.bottom * sy + h * 0.12f
            out.add(PdfTextOp(x, y, size, clean, invisible = true))
        }
        return out
    }

    /** Build visible OCR text ops for an editable text-layer preview. */
    fun visibleTextOps(ocr: OcrResult, pageWidth: Float, pageHeight: Float, color: Int): List<PdfTextOp> {
        if (ocr.lines.isEmpty() || ocr.imageWidth <= 0 || ocr.imageHeight <= 0) return emptyList()
        val sx = pageWidth / ocr.imageWidth
        val sy = pageHeight / ocr.imageHeight
        return ocr.lines.mapNotNull { line ->
            val clean = line.text.trim()
            if (clean.isEmpty()) null else {
                val h = (line.bottom - line.top).coerceAtLeast(4f) * sy
                PdfTextOp(line.left * sx, pageHeight - line.bottom * sy + h * 0.12f,
                    (h * 0.78f).coerceIn(4f, 144f), clean, color = color)
            }
        }
    }

    suspend fun recognizeFile(bitmapProvider: () -> Bitmap?): OcrResult? = withContext(Dispatchers.IO) {
        try {
            val bitmap = bitmapProvider() ?: return@withContext null
            try { recognize(bitmap) } finally { bitmap.recycle() }
        } catch (e: CancellationException) { throw e }
        catch (_: Exception) { null }
    }

    /** Rebuild an OCR'ed scan PDF from stored page metadata without re-running OCR. */
    fun writeSearchablePdf(file: File, pages: List<ScanPage>, metadata: PdfMetadata,
                           imageFor: (ScanPage) -> File) {
        val pdfPages = ArrayList<PdfImagePage>(pages.size)
        for (page in pages) {
            val bytes = imageFor(page).takeIf { it.isFile }?.readBytes()
                ?: error("Scan page image is missing")
            val w = page.rawWidth.coerceAtLeast(1)
            val h = page.rawHeight.coerceAtLeast(1)
            val pageW = 595f
            val pageH = (595f * h / w).coerceIn(200f, 1600f)
            pdfPages.add(PdfImagePage(
                width = pageW, height = pageH, jpeg = bytes,
                pixelWidth = w, pixelHeight = h,
                text = page.ocr?.let { searchableTextOps(it, pageW, pageH) }.orEmpty()
            ))
        }
        val out = PdfWriter.build(pdfPages, metadata,
            pages.mapIndexed { index, p -> PdfBookmark(p.label.ifBlank { "Page ${index + 1}" }, index) })
        file.writeBytes(out)
    }
}
