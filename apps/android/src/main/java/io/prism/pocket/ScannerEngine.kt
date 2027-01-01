package io.prism.pocket

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RectF
import android.net.Uri
import androidx.compose.ui.geometry.Offset
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.UUID
import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt

internal data class ScanPage(
    val id: String,
    val file: String,
    val rawWidth: Int,
    val rawHeight: Int,
    val corners: DocumentCorners = DocumentCorners.FULL,
    val rotation: Int = 0,
    val filter: DocumentFilter = DocumentFilter.ORIGINAL,
    val brightness: Float = 0f,
    val contrast: Float = 1f,
    val crop: RectF? = null,
    val label: String = "",
    val ocr: OcrResult? = null,
    val createdAt: Long = System.currentTimeMillis()
) {
    fun adjustments(): ScanAdjustments = ScanAdjustments(filter, brightness, contrast)

    fun toJson(): JSONObject = JSONObject()
        .put("id", id).put("file", file)
        .put("rawWidth", rawWidth).put("rawHeight", rawHeight)
        .put("corners", JSONArray().apply {
            corners.points().forEach { p -> put(JSONArray().put(p.x.toDouble()).put(p.y.toDouble())) }
        })
        .put("rotation", rotation)
        .put("filter", filter.name)
        .put("brightness", brightness.toDouble())
        .put("contrast", contrast.toDouble())
        .put("label", label)
        .put("createdAt", createdAt)
        .put("ocr", ocr?.toJson() ?: JSONObject.NULL)
        .put("crop", crop?.let { JSONArray().put(it.left.toDouble()).put(it.top.toDouble())
            .put(it.right.toDouble()).put(it.bottom.toDouble()) } ?: JSONObject.NULL)

    companion object {
        fun fromJson(o: JSONObject): ScanPage {
            val pts = o.optJSONArray("corners")
            val corners = if (pts != null && pts.length() == 4) {
                DocumentCorners(
                    Offset(pts.getJSONArray(0).getDouble(0).toFloat(), pts.getJSONArray(0).getDouble(1).toFloat()),
                    Offset(pts.getJSONArray(1).getDouble(0).toFloat(), pts.getJSONArray(1).getDouble(1).toFloat()),
                    Offset(pts.getJSONArray(2).getDouble(0).toFloat(), pts.getJSONArray(2).getDouble(1).toFloat()),
                    Offset(pts.getJSONArray(3).getDouble(0).toFloat(), pts.getJSONArray(3).getDouble(1).toFloat())
                )
            } else DocumentCorners.FULL
            val cropArr = o.optJSONArray("crop")
            val crop = if (cropArr != null && cropArr.length() == 4)
                RectF(cropArr.getDouble(0).toFloat(), cropArr.getDouble(1).toFloat(),
                    cropArr.getDouble(2).toFloat(), cropArr.getDouble(3).toFloat())
            else null
            val filter = runCatching { DocumentFilter.valueOf(o.optString("filter", "ORIGINAL")) }
                .getOrDefault(DocumentFilter.ORIGINAL)
            return ScanPage(
                id = o.getString("id"), file = o.getString("file"),
                rawWidth = o.optInt("rawWidth", 1).coerceAtLeast(1),
                rawHeight = o.optInt("rawHeight", 1).coerceAtLeast(1),
                corners = corners, rotation = ((o.optInt("rotation", 0) % 360) + 360) % 360,
                filter = filter, brightness = o.optDouble("brightness", 0.0).toFloat(),
                contrast = o.optDouble("contrast", 1.0).toFloat(),
                crop = crop, label = o.optString("label", ""),
                ocr = OcrResult.fromJson(o.optJSONObject("ocr")?.toString()),
                createdAt = o.optLong("createdAt", System.currentTimeMillis())
            )
        }
    }
}

internal data class ScanSession(
    val id: String,
    var title: String,
    var pages: List<ScanPage>,
    val createdAt: Long = System.currentTimeMillis(),
    var updatedAt: Long = System.currentTimeMillis(),
    var tags: List<String> = emptyList(),
    var metadata: PdfMetadata = PdfMetadata(title = title)
) {
    fun toJson(): JSONObject = JSONObject()
        .put("id", id).put("title", title).put("createdAt", createdAt).put("updatedAt", updatedAt)
        .put("pages", JSONArray().also { arr -> pages.forEach { arr.put(it.toJson()) } })
        .put("tags", JSONArray().apply { tags.forEach { put(it) } })
        .put("metadata", JSONObject()
            .put("title", metadata.title).put("author", metadata.author)
            .put("subject", metadata.subject).put("keywords", metadata.keywords)
            .put("creator", metadata.creator))

    companion object {
        fun fromJson(o: JSONObject): ScanSession {
            val arr = o.optJSONArray("pages") ?: JSONArray()
            val pages = ArrayList<ScanPage>(arr.length())
            for (i in 0 until arr.length()) pages.add(ScanPage.fromJson(arr.getJSONObject(i)))
            val tagsArr = o.optJSONArray("tags") ?: JSONArray()
            val tags = List(tagsArr.length()) { tagsArr.optString(it) }
            val m = o.optJSONObject("metadata")
            val metadata = PdfMetadata(
                title = m?.optString("title", "") ?: "",
                author = m?.optString("author", "") ?: "",
                subject = m?.optString("subject", "") ?: "",
                keywords = m?.optString("keywords", "") ?: "",
                creator = m?.optString("creator", "PRISM Pocket") ?: "PRISM Pocket"
            )
            return ScanSession(o.getString("id"), o.optString("title", "Scan"),
                pages, o.optLong("createdAt", System.currentTimeMillis()),
                o.optLong("updatedAt", System.currentTimeMillis()), tags, metadata)
        }
    }
}

/**
 * Durable, non-destructive scan sessions stored in the app sandbox. Raw captures
 * are bounded and kept separate from edge/filter/crop metadata so users can
 * revise edits without re-scanning. All mutations write atomically.
 */
internal class ScanStore(private val context: Context) {
    private val root = File(context.filesDir, "scans")
    companion object { private val lock = Any() }

    private fun sessionDir(id: String): File {
        require(id.matches(Regex("[A-Za-z0-9-]{1,64}"))) { "Invalid scan session" }
        return File(root, id).apply { mkdirs() }
    }

    private fun metaFile(id: String) = File(sessionDir(id), "session.json")
    private fun pageFile(id: String, name: String): File {
        require(name.matches(Regex("[A-Za-z0-9._-]{1,96}"))) { "Invalid scan page file" }
        return File(sessionDir(id), name)
    }

    private fun writeAtomic(file: File, bytes: ByteArray) {
        LocalFiles.replace(file, bytes)
    }

    fun listSessions(): List<ScanSession> = synchronized(lock) {
        root.mkdirs()
        val dirs = root.listFiles()?.filter { it.isDirectory }?.sortedByDescending { it.lastModified() }
            .orEmpty()
        dirs.mapNotNull { dir ->
            runCatching {
                val json = File(dir, "session.json").takeIf { it.isFile }?.readText() ?: return@runCatching null
                ScanSession.fromJson(JSONObject(json))
            }.getOrNull()
        }
    }

    fun load(id: String): ScanSession? = synchronized(lock) {
        runCatching {
            val f = metaFile(id)
            if (!f.isFile) null else ScanSession.fromJson(JSONObject(f.readText()))
        }.getOrNull()
    }

    fun create(title: String = "Scan ${stamp()}"): ScanSession = synchronized(lock) {
        val session = ScanSession(UUID.randomUUID().toString(), title.take(120), emptyList(),
            metadata = PdfMetadata(title = title.take(120)))
        saveLocked(session)
        session
    }

    fun save(session: ScanSession) = synchronized(lock) { saveLocked(session) }

    private fun saveLocked(session: ScanSession) {
        sessionDir(session.id)
        session.updatedAt = System.currentTimeMillis()
        session.metadata = session.metadata.copy(title = session.metadata.title.ifBlank { session.title })
        writeAtomic(metaFile(session.id), session.toJson().toString().toByteArray())
    }

    fun delete(id: String) = synchronized(lock) {
        runCatching { sessionDir(id).deleteRecursively() }
    }

    fun addPage(sessionId: String, bitmap: Bitmap, corners: DocumentCorners = DocumentCorners.FULL,
                label: String = "", maxSide: Int = 2600, replaceId: String? = null): Pair<ScanSession, ScanPage> = synchronized(lock) {
        val session = load(sessionId) ?: error("Scan session is unavailable")
        val previous = replaceId?.let { key -> session.pages.single { it.id == key } }
        require(previous != null || session.pages.size < 200) { "A scan can contain at most 200 pages" }
        val bounded = DocumentImaging.compress(bitmap, maxSide, 92)
        val id = UUID.randomUUID().toString()
        val name = "p-$id.jpg"
        val target = pageFile(sessionId, name)
        val jpeg = DocumentImaging.jpeg(bounded, 92)
        writeAtomic(target, jpeg)
        val w = bounded.width.coerceAtLeast(1)
        val h = bounded.height.coerceAtLeast(1)
        if (bounded !== bitmap) bounded.recycle()
        val fixed = ScanPage(id, name, w, h, corners = corners, label = label)
        session.pages = if (previous == null) session.pages + fixed
            else session.pages.map { if (it == previous) fixed else it }
        if (session.pages.size == 1) session.title = session.title.ifBlank { "Scan ${stamp()}" }
        saveLocked(session)
        previous?.let { pageFile(sessionId, it.file).delete() }
        session to fixed
    }

    suspend fun addPageAsync(sessionId: String, bitmap: Bitmap, corners: DocumentCorners = DocumentCorners.FULL,
                             label: String = ""): Pair<ScanSession, ScanPage> =
        withContext(Dispatchers.IO) { addPage(sessionId, bitmap, corners, label) }

    fun importBitmap(sessionId: String, bitmap: Bitmap): Pair<ScanSession, ScanPage> {
        val detected = runCatching { DocumentImaging.detectDocumentCorners(bitmap)?.corners }
            .getOrNull() ?: DocumentCorners.FULL
        return addPage(sessionId, bitmap, detected)
    }

    fun updatePage(sessionId: String, pageId: String, transform: (ScanPage) -> ScanPage): ScanSession {
        synchronized(lock) {
            val session = load(sessionId) ?: error("Scan session is unavailable")
            session.pages = session.pages.map { if (it.id != pageId) it else {
                val next = transform(it)
                if (it.copy(ocr = next.ocr) == next) next else next.copy(ocr = null)
            } }
            saveLocked(session)
            return session
        }
    }

    fun duplicatePage(sessionId: String, pageId: String): ScanSession = synchronized(lock) {
        val session = load(sessionId) ?: error("Scan session is unavailable")
        val index = session.pages.indexOfFirst { it.id == pageId }
        require(index >= 0) { "Page not found" }
        require(session.pages.size < 200) { "A scan can contain at most 200 pages" }
        val source = session.pages[index]
        val newId = UUID.randomUUID().toString()
        val name = "p-$newId.jpg"
        val src = pageFile(sessionId, source.file)
        require(src.isFile) { "Scan page image is missing" }
        writeAtomic(pageFile(sessionId, name), src.readBytes())
        val copy = source.copy(id = newId, file = name, createdAt = System.currentTimeMillis())
        session.pages = session.pages.toMutableList().apply { add(index + 1, copy) }
        saveLocked(session)
        session
    }

    fun reorder(sessionId: String, from: Int, to: Int): ScanSession {
        synchronized(lock) {
            val session = load(sessionId) ?: error("Scan session is unavailable")
            if (from !in session.pages.indices || to !in session.pages.indices || from == to) return session
            val list = session.pages.toMutableList()
            val page = list.removeAt(from)
            list.add(to.coerceIn(0, list.size), page)
            session.pages = list
            saveLocked(session)
            return session
        }
    }

    fun removePage(sessionId: String, pageId: String): ScanSession {
        synchronized(lock) {
            val session = load(sessionId) ?: error("Scan session is unavailable")
            val target = session.pages.firstOrNull { it.id == pageId }
            session.pages = session.pages.filterNot { it.id == pageId }
            saveLocked(session)
            if (target != null) runCatching { pageFile(sessionId, target.file).delete() }
            return session
        }
    }

    /** Decode the unmodified raw capture for interactive corner adjustment. */
    fun rawBitmap(sessionId: String, page: ScanPage, maxDim: Int = 1400): Bitmap {
        val file = pageFile(sessionId, page.file)
        require(file.isFile) { "Scan page image is missing" }
        return DocumentImaging.decodeBytes(DocumentImaging.readBounded(file.inputStream()), maxDim)
    }

    /** Render a page at a bounded size with all non-destructive adjustments applied. */
    fun render(sessionId: String, page: ScanPage, maxDim: Int = 1600): Bitmap {
        val file = pageFile(sessionId, page.file)
        require(file.isFile) { "Scan page image is missing" }
        var bitmap = DocumentImaging.decodeBytes(DocumentImaging.readBounded(file.inputStream()), maxDim)
        try {
            if (!page.corners.isFull()) {
                val warped = DocumentImaging.warp(bitmap, page.corners)
                if (warped !== bitmap) bitmap.recycle()
                bitmap = warped
            }
            if (page.rotation != 0) {
                val rotated = DocumentImaging.rotate(bitmap, page.rotation)
                if (rotated !== bitmap) bitmap.recycle()
                bitmap = rotated
            }
            if (page.crop != null) {
                val c = page.crop
                if (c.width() > .02f && c.height() > .02f && !(c.left <= .001f && c.top <= .001f && c.right >= .999f && c.bottom >= .999f)) {
                    // Bitmap.createBitmap shares pixels with the source for full-width crops;
                    // copy first so the source can be recycled safely.
                    val cropped = DocumentImaging.crop(bitmap, c)
                    val copy = if (cropped === bitmap) bitmap.copy(Bitmap.Config.ARGB_8888, false) else cropped
                    if (copy !== bitmap) bitmap.recycle()
                    bitmap = copy
                }
            }
            val adjusted = DocumentImaging.applyFilter(bitmap, page.adjustments())
            if (adjusted !== bitmap) bitmap.recycle()
            bitmap = adjusted
            return bitmap
        } catch (e: Exception) {
            bitmap.recycle()
            throw e
        }
    }

    fun bakeCrop(sessionId: String, pageId: String, crop: RectF): ScanSession {
        val session = load(sessionId) ?: error("Scan session is unavailable")
        val page = session.pages.firstOrNull { it.id == pageId } ?: error("Page not found")
        val rendered = render(sessionId, page.copy(filter = DocumentFilter.ORIGINAL, brightness = 0f, contrast = 1f), 2400)
        try {
            val cropOnly = DocumentImaging.crop(rendered, crop)
            val copy = if (cropOnly === rendered) rendered.copy(Bitmap.Config.ARGB_8888, false) else cropOnly
            try {
                val jpeg = DocumentImaging.jpeg(copy, 92)
                synchronized(lock) {
                    val name = "${java.util.UUID.randomUUID()}.jpg"
                    writeAtomic(pageFile(sessionId, name), jpeg)
                    val updated = page.copy(file = name, rawWidth = copy.width, rawHeight = copy.height,
                        corners = DocumentCorners.FULL, rotation = 0, crop = null, ocr = null)
                    val fresh = load(sessionId) ?: error("Scan session is unavailable")
                    fresh.pages = fresh.pages.map { if (it.id == pageId) updated else it }
                    saveLocked(fresh)
                    return fresh
                }
            } finally {
                if (copy !== rendered) copy.recycle()
            }
        } finally {
            rendered.recycle()
        }
    }

    // OCR boxes belong to one precise page revision. Reject stale camera and edit results.
    private fun storeRecognition(sessionId:String, source:ScanPage, result:OcrResult):ScanSession = synchronized(lock) {
        val fresh=load(sessionId) ?: error("Scan unavailable")
        val page=fresh.pages.singleOrNull { it.id==source.id } ?: error("Page removed")
        require(page==source) { "Page changed. Reopen it before editing text." }
        fresh.pages=fresh.pages.map { if(it.id==page.id) it.copy(ocr=result) else it }
        saveLocked(fresh)
        fresh
    }

    fun correctLines(sessionId:String, page:ScanPage, values:List<String>):ScanSession {
        val old=requireNotNull(page.ocr)
        require(values.size==old.lines.size && values.all { it.length<=4096 && !it.contains('\n') })
        val text=values.joinToString("\n")
        require(text.toByteArray().size<=262144) { "Corrected page exceeds 256 KiB" }
        val lines=old.lines.mapIndexed { i,line -> line.copy(text=values[i]) }
        return storeRecognition(sessionId,page,old.copy(text=text,lines=lines))
    }

    suspend fun recognizePage(sessionId: String, pageId: String): OcrResult? = withContext(Dispatchers.IO) {
        val session = load(sessionId) ?: return@withContext null
        val page = session.pages.firstOrNull { it.id == pageId } ?: return@withContext null
        val bitmap = render(sessionId, page, 2200)
        try {
            val result = OcrEngine.recognize(bitmap)
            if (result.lines.isEmpty() && page.ocr?.lines?.isNotEmpty()==true) return@withContext null
            storeRecognition(sessionId,page,result)
            result
        } catch (_: Exception) {
            null
        } finally {
            bitmap.recycle()
        }
    }

    suspend fun recognizeAll(sessionId: String, onProgress: (Int, Int) -> Unit = { _, _ -> }): ScanSession? =
        withContext(Dispatchers.IO) {
            val session = load(sessionId) ?: return@withContext null
            session.pages.forEachIndexed { index, page ->
                onProgress(index, session.pages.size)
                if (page.ocr == null) recognizePage(sessionId, page.id)
            }
            load(sessionId)
        }

    suspend fun exportPdfFile(sessionId: String, maxDim: Int = 2400, quality: Int = 88,
                       includeOcr: Boolean = true, searchable: Boolean = true): File {
        val session = load(sessionId) ?: error("Scan session is unavailable")
        require(session.pages.isNotEmpty()) { "Add at least one page first" }
        val pages = ArrayList<PdfImagePage>(session.pages.size)
        val bookmarks = ArrayList<PdfBookmark>()
        session.pages.forEachIndexed { index, page ->
            val bitmap = render(sessionId, page, maxDim)
            try {
                val jpeg = DocumentImaging.jpeg(bitmap, quality)
                val pageW = min(595f, 2400f * bitmap.width / bitmap.height)
                val pageH = pageW * bitmap.height / bitmap.width
                val ocr = if (searchable && includeOcr && page.ocr == null) {
                    OcrEngine.recognize(bitmap).also { result ->
                        storeRecognition(sessionId,page,result)
                    }
                } else page.ocr
                val ops = if (searchable) ocr?.let { OcrEngine.searchableTextOps(it, pageW, pageH) }.orEmpty() else emptyList()
                pages.add(PdfImagePage(pageW, pageH, jpeg, bitmap.width, bitmap.height, text = ops))
                bookmarks.add(PdfBookmark(page.label.ifBlank { "Page ${index + 1}" }, index))
            } finally {
                bitmap.recycle()
            }
        }
        val metadata = session.metadata.copy(
            title = session.metadata.title.ifBlank { session.title },
            creator = session.metadata.creator.ifBlank { "PRISM Pocket Scanner" }
        )
        val bytes = PdfWriter.build(pages, metadata, bookmarks)
        val out = File(cacheDirSafe(), "scan-${session.id}-${System.currentTimeMillis()}.pdf")
        try {
            out.writeBytes(bytes)
            // Decode the serialized PDF through an independent renderer before publishing it.
            DocumentImaging.forEachPdfPage(context, Uri.fromFile(out), pages.size, 512) { index, image ->
                val row = IntArray(image.width)
                var marks = 0
                for (y in 0 until image.height) {
                    image.getPixels(row, 0, row.size, 0, y, row.size, 1)
                    marks += row.count { minOf(Color.red(it), Color.green(it), Color.blue(it)) < 245 }
                    if (marks >= 8) break
                }
                check(marks >= 8) { "Page ${index + 1} appears blank. Check the crop or retake it." }
            }
            return out
        } catch (e: Exception) {
            out.delete()
            throw e
        }
    }

    private fun cacheDirSafe(): File = File(context.cacheDir, "exports").apply { mkdirs() }

    fun exportImages(sessionId: String): List<File> {
        val session = load(sessionId) ?: error("Scan session is unavailable")
        val dir = File(cacheDirSafe(), "scan-${session.id}-images").apply { mkdirs() }
        return session.pages.mapIndexed { index, page ->
            val bitmap = render(sessionId, page, 2200)
            try {
                File(dir, "page-${index + 1}.jpg").apply { writeBytes(DocumentImaging.jpeg(bitmap, 92)) }
            } finally { bitmap.recycle() }
        }
    }

    private fun stamp(): String =
        SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.US).format(Date())
}

/** Create a single image -> PDF conversion using the shared writer (metadata + bounded pages). */
internal fun buildImagePdf(context: Context, uris: List<Uri>, metadata: PdfMetadata = PdfMetadata(),
                          maxDim: Int = 2200, quality: Int = 88): ByteArray {
    require(uris.isNotEmpty()) { "Select at least one image" }
    require(uris.size <= 200) { "Up to 200 images per PDF" }
    val pages = ArrayList<PdfImagePage>(uris.size)
    for (uri in uris) {
        val bitmap = DocumentImaging.decode(context.contentResolver, uri, maxDim)
        try {
            val jpeg = DocumentImaging.jpeg(bitmap, quality)
            val pageW = 595f
            val pageH = (595f * bitmap.height / bitmap.width.coerceAtLeast(1)).coerceIn(120f, 2400f)
            pages.add(PdfImagePage(pageW, pageH, jpeg, bitmap.width, bitmap.height))
        } finally { bitmap.recycle() }
    }
    return PdfWriter.build(pages, metadata.copy(creator = metadata.creator.ifBlank { "PRISM Pocket" }))
}

/** Draw a signature stroke overlay source into a page-sized transparent bitmap. */
internal fun signatureBitmap(strokes: List<List<Offset>>, width: Int, height: Int, color: Int = Color.BLACK): Bitmap {
    val out = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888)
    val canvas = Canvas(out)
    val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        this.color = color
        style = Paint.Style.STROKE
        strokeWidth = max(2f, min(width, height) / 90f)
        strokeCap = Paint.Cap.ROUND
        strokeJoin = Paint.Join.ROUND
    }
    for (stroke in strokes) {
        if (stroke.size < 2) {
            if (stroke.size == 1) canvas.drawCircle(stroke[0].x * width, stroke[0].y * height, paint.strokeWidth, paint)
            continue
        }
        var prev = Offset(stroke[0].x * width, stroke[0].y * height)
        for (i in 1 until stroke.size) {
            val next = Offset(stroke[i].x * width, stroke[i].y * height)
            canvas.drawLine(prev.x, prev.y, next.x, next.y, paint)
            prev = next
        }
    }
    return out
}
