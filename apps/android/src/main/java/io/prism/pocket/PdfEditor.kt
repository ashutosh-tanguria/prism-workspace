package io.prism.pocket

import androidx.compose.ui.geometry.Offset
import kotlin.math.abs
import kotlin.math.max
import kotlin.math.min

internal data class PdfPageEntry(
    val source: PdfPool?,
    var dict: PdfDict,
    var rotation: Int,
    val overlays: MutableList<PdfOverlay> = ArrayList(),
    val annotations: MutableList<PdfAnnotation> = ArrayList()
) {
    fun cloneEntry(): PdfPageEntry = PdfPageEntry(
        source, dict.copy(), rotation, overlays.toMutableList(), annotations.toMutableList()
    )
}

internal sealed class PdfOverlay
internal data class TextOverlay(
    val text: String,
    val x: Float,
    val y: Float,
    val fontSize: Float,
    val color: Int,
    val opacity: Float,
    val rotation: Float,
    val bold: Boolean,
    val centered: Boolean
) : PdfOverlay()

internal data class ImageOverlay(
    val jpeg: ByteArray,
    val pixelWidth: Int,
    val pixelHeight: Int,
    val left: Float,
    val top: Float,
    val width: Float,
    val height: Float,
    val opacity: Float
) : PdfOverlay()

internal data class SignatureOverlay(
    val strokes: List<List<Offset>>,
    val color: Int,
    val strokeWidth: Float,
    val opacity: Float
) : PdfOverlay()

internal sealed class PdfAnnotation
internal data class StickyNoteAnnotation(
    val x: Float, val y: Float, val text: String, val author: String, val color: Int
) : PdfAnnotation()
internal data class HighlightAnnotation(
    val left: Float, val top: Float, val right: Float, val bottom: Float,
    val color: Int, val contents: String
) : PdfAnnotation()
internal data class FreeTextAnnotation(
    val left: Float, val top: Float, val right: Float, val bottom: Float,
    val text: String, val fontSize: Float, val color: Int
) : PdfAnnotation()
internal data class InkAnnotation(
    val strokes: List<List<Offset>>, val color: Int, val width: Float, val contents: String
) : PdfAnnotation()

internal class PdfEditor private constructor(
    val pages: MutableList<PdfPageEntry>,
    var metadata: PdfMetadata,
    val bookmarks: MutableList<PdfBookmark>,
    internal var inheritedSecurity: PdfSecurity?,
    internal var inheritedId: ByteArray
) {
    val pageCount: Int get() = pages.size

    fun info(): PdfDocumentInfo = PdfDocumentInfo(pageCount,
        pages.mapIndexed { i, p ->
            val (w, h) = displaySize(p)
            PdfPageInfo(i, w, h, p.rotation)
        }, metadata, inheritedSecurity != null)

    fun setRotation(index: Int, degrees: Int) {
        val p = pages.getOrNull(index) ?: return
        p.rotation = PdfPool.normalizeRotation(degrees)
    }

    fun rotatePage(index: Int, delta: Int = 90) {
        val p = pages.getOrNull(index) ?: return
        p.rotation = PdfPool.normalizeRotation(p.rotation + delta)
    }

    /** Crop relative to the currently displayed page (0..1 top-left coordinates). */
    fun cropPage(index: Int, left: Float, top: Float, right: Float, bottom: Float) {
        val p = pages.getOrNull(index) ?: error("Page not found")
        val l = left.coerceIn(0f, .99f); val t = top.coerceIn(0f, .99f)
        val r = right.coerceIn(.01f, 1f); val b = bottom.coerceIn(.01f, 1f)
        require(r - l >= .02f && b - t >= .02f) { "Crop area is too small" }
        val (dw, dh) = displaySize(p)
        val pts = listOf(
            displayToPdf(p, l * dw, t * dh), displayToPdf(p, r * dw, t * dh),
            displayToPdf(p, l * dw, b * dh), displayToPdf(p, r * dw, b * dh)
        )
        val minX = pts.minOf { it.first }; val maxX = pts.maxOf { it.first }
        val minY = pts.minOf { it.second }; val maxY = pts.maxOf { it.second }
        require(maxX - minX >= 3f && maxY - minY >= 3f) { "Crop area is too small" }
        p.dict["CropBox"] = PdfArray(mutableListOf(
            PdfNumber(minX.toDouble()), PdfNumber(minY.toDouble()),
            PdfNumber(maxX.toDouble()), PdfNumber(maxY.toDouble())))
    }

    fun resetCrop(index: Int) {
        val p = pages.getOrNull(index) ?: return
        p.dict.map.remove("CropBox")
    }

    fun reorder(from: Int, to: Int) {
        if (from !in pages.indices || to !in pages.indices || from == to) return
        val entry = pages.removeAt(from)
        pages.add(to.coerceIn(0, pages.size), entry)
        val updated = bookmarks.mapNotNull { b ->
            val next = when {
                b.page == from -> to
                from < to && b.page in (from + 1)..to -> b.page - 1
                from > to && b.page in to until from -> b.page + 1
                else -> b.page
            }
            b.copy(page = next)
        }
        bookmarks.clear(); bookmarks.addAll(updated)
    }

    fun removePage(index: Int) {
        if (index !in pages.indices) return
        pages.removeAt(index)
        val updated = bookmarks.mapNotNull { b ->
            when {
                b.page == index -> null
                b.page > index -> b.copy(page = b.page - 1)
                else -> b
            }
        }
        bookmarks.clear(); bookmarks.addAll(updated)
    }

    fun duplicatePage(index: Int) {
        if (index !in pages.indices) return
        require(pages.size < 20_000) { "Page limit reached" }
        pages.add(index + 1, pages[index].cloneEntry())
        bookmarks.replaceAll { if (it.page > index) it.copy(page = it.page+1) else it }
    }

    fun rotateAll(delta: Int = 90) {
        for (p in pages) p.rotation = PdfPool.normalizeRotation(p.rotation + delta)
    }

    fun extract(indices: List<Int>): PdfEditor {
        require(indices.size in 1..20_000 && indices.all { it in pages.indices }) { "Invalid page selection" }
        val copied = indices.map { pages[it].cloneEntry() }
        val byPage = bookmarks.groupBy { it.page }
        val marks = mutableListOf<PdfBookmark>()
        indices.forEachIndexed { target, source ->
            for (mark in byPage[source].orEmpty()) {
                require(marks.size < 20_000) { "Too many bookmarks in repeated pages" }
                marks.add(PdfBookmark(mark.title, target))
            }
        }
        return PdfEditor(copied.toMutableList(), metadata.copy(),
            marks, inheritedSecurity, inheritedId.copyOf())
    }

    fun insert(other: PdfEditor, at: Int = pages.size) {
        require(pages.size + other.pages.size <= 20_000) { "Page limit reached" }
        val offset = at.coerceIn(0, pages.size)
        val copied = other.pages.map { it.cloneEntry() }
        pages.addAll(offset, copied)
        if (inheritedSecurity == null && other.inheritedSecurity != null) {
            inheritedSecurity = other.inheritedSecurity
            inheritedId = other.inheritedId.copyOf()
        }
        val shifted = bookmarks.map { if (it.page >= offset) it.copy(page = it.page+copied.size) else it }.toMutableList()
        for ((oldIndex, entry) in other.pages.withIndex()) {
            other.bookmarks.filter { it.page == oldIndex }.forEach {
                shifted.add(PdfBookmark(it.title, offset + oldIndex))
            }
        }
        bookmarks.clear(); bookmarks.addAll(shifted)
        if (metadata.title.isBlank() && other.metadata.title.isNotBlank()) metadata = metadata.copy(title = other.metadata.title)
    }

    fun clone(): PdfEditor = PdfEditor(
        pages.map { it.cloneEntry() }.toMutableList(), metadata.copy(),
        bookmarks.toMutableList(), inheritedSecurity, inheritedId.copyOf()
    )

    fun addTextOverlay(index: Int, text: String, x: Float = .08f, y: Float = .08f,
                       fontSize: Float = 14f, color: Int = 0xFF111827.toInt(),
                       opacity: Float = 1f, rotation: Float = 0f, bold: Boolean = false,
                       centered: Boolean = false) {
        val p = pages.getOrNull(index) ?: error("Page not found")
        if (text.isBlank()) return
        p.overlays.add(TextOverlay(text, x.coerceIn(0f, 1f), y.coerceIn(0f, 1f),
            fontSize.coerceIn(4f, 200f), color, opacity.coerceIn(.02f, 1f),
            rotation, bold, centered))
    }

    fun addWatermark(text: String, fontSize: Float = 54f, color: Int = 0xFF6B7280.toInt(),
                     opacity: Float = .18f, rotation: Float = 45f,
                     pageIndices: List<Int>? = null, bold: Boolean = true) {
        if (text.isBlank()) return
        val targets = pageIndices?.filter { it in pages.indices } ?: pages.indices.toList()
        for (i in targets) {
            pages[i].overlays.add(TextOverlay(text, .5f, .5f, fontSize, color, opacity,
                rotation, bold, true))
        }
    }

    fun addImageOverlay(index: Int, jpeg: ByteArray, pixelWidth: Int, pixelHeight: Int,
                        left: Float = .1f, top: Float = .1f, width: Float = .5f, height: Float = .3f,
                        opacity: Float = 1f) {
        require(jpeg.isNotEmpty() && pixelWidth > 0 && pixelHeight > 0) { "Invalid image overlay" }
        val p = pages.getOrNull(index) ?: error("Page not found")
        require(jpeg.size <= 32 shl 20) { "Image overlay exceeds local limit" }
        p.overlays.add(ImageOverlay(jpeg, pixelWidth, pixelHeight,
            left.coerceIn(0f, 1f), top.coerceIn(0f, 1f),
            width.coerceIn(.01f, 1f), height.coerceIn(.01f, 1f), opacity.coerceIn(.02f, 1f)))
    }

    fun addSignature(index: Int, strokes: List<List<Offset>>, color: Int = 0xFF111827.toInt(),
                     strokeWidth: Float = 2.5f, opacity: Float = 1f) {
        val p = pages.getOrNull(index) ?: error("Page not found")
        val clean = strokes.map { stroke -> stroke.map { Offset(it.x.coerceIn(0f, 1f), it.y.coerceIn(0f, 1f)) } }
            .filter { it.isNotEmpty() }
        if (clean.isEmpty()) return
        require(clean.sumOf { it.size } <= 20_000) { "Signature has too many points" }
        p.overlays.add(SignatureOverlay(clean, color, strokeWidth.coerceIn(.5f, 24f), opacity.coerceIn(.05f, 1f)))
    }

    fun addStickyNote(index: Int, x: Float, y: Float, text: String, author: String = "",
                      color: Int = 0xFFFFD037.toInt()) {
        val p = pages.getOrNull(index) ?: error("Page not found")
        if (text.isBlank()) return
        p.annotations.add(StickyNoteAnnotation(x.coerceIn(0f, 1f), y.coerceIn(0f, 1f),
            text.take(4000), author.take(120), color))
    }

    fun addHighlight(index: Int, left: Float, top: Float, right: Float, bottom: Float,
                     color: Int = 0xFFFFD037.toInt(), contents: String = "") {
        val p = pages.getOrNull(index) ?: error("Page not found")
        val l = left.coerceIn(0f, 1f); val t = top.coerceIn(0f, 1f)
        val r = right.coerceIn(0f, 1f); val b = bottom.coerceIn(0f, 1f)
        if (r - l < .005f || b - t < .005f) return
        p.annotations.add(HighlightAnnotation(l, t, r, b, color, contents.take(2000)))
    }

    fun addFreeText(index: Int, left: Float, top: Float, right: Float, bottom: Float,
                    text: String, fontSize: Float = 12f, color: Int = 0xFF111827.toInt()) {
        val p = pages.getOrNull(index) ?: error("Page not found")
        if (text.isBlank()) return
        val l = left.coerceIn(0f, 1f); val t = top.coerceIn(0f, 1f)
        val r = right.coerceIn(0f, 1f); val b = bottom.coerceIn(0f, 1f)
        if (r - l < .01f || b - t < .005f) return
        p.annotations.add(FreeTextAnnotation(l, t, r, b, text.take(4000),
            fontSize.coerceIn(5f, 72f), color))
    }

    fun addInk(index: Int, strokes: List<List<Offset>>, color: Int = 0xFFED3346.toInt(),
               width: Float = 2.2f, contents: String = "") {
        val p = pages.getOrNull(index) ?: error("Page not found")
        val clean = strokes.map { stroke -> stroke.map { Offset(it.x.coerceIn(0f, 1f), it.y.coerceIn(0f, 1f)) } }
            .filter { it.isNotEmpty() }
        if (clean.isEmpty()) return
        require(clean.sumOf { it.size } <= 40_000) { "Ink annotation exceeds local limit" }
        p.annotations.add(InkAnnotation(clean, color, width.coerceIn(.5f, 20f), contents.take(2000)))
    }

    fun clearOverlays(index: Int) {
        pages.getOrNull(index)?.overlays?.clear()
    }

    fun clearAnnotations(index: Int) {
        pages.getOrNull(index)?.annotations?.clear()
    }

    fun addBookmark(title: String, page: Int) {
        val clean = title.trim().take(200).ifBlank { return }
        val index = page.coerceIn(0, (pageCount - 1).coerceAtLeast(0))
        bookmarks.removeAll { it.page == index && it.title == clean }
        bookmarks.add(PdfBookmark(clean, index))
        bookmarks.sortBy { it.page }
    }

    fun save(compress: Boolean = true, removeEncryption: Boolean = false,
             newUserPassword: String? = null, newOwnerPassword: String? = null): ByteArray =
        PdfSave.write(this, compress, removeEncryption, newUserPassword, newOwnerPassword)

    companion object {
        fun open(bytes: ByteArray, password: String? = null): PdfEditor {
            val pool = PdfPool(bytes, password)
            val seeds = pool.loadPages()
            require(seeds.isNotEmpty()) { "This PDF has no pages" }
            val entries = seeds.map { PdfPageEntry(it.pool, it.dict, it.rotation) }
            val refMap = seeds.mapIndexedNotNull { i, s -> s.pageNum?.let { it to i } }.toMap()
            val marks = pool.loadBookmarks(refMap).toMutableList()
            return PdfEditor(entries.toMutableList(), pool.metadata(), marks,
                pool.security, pool.fileId)
        }

        fun merge(documents: List<PdfEditor>): PdfEditor {
            require(documents.isNotEmpty()) { "Select at least one PDF" }
            val first = documents.first()
            val result = PdfEditor(ArrayList(), first.metadata.copy(),
                ArrayList(), null, first.inheritedId.copyOf())
            for (doc in documents) result.insert(doc, result.pages.size)
            return result
        }
    }
}

internal fun visibleBox(page: PdfPageEntry): FloatArray {
    fun parse(arr: PdfArray?): FloatArray? {
        if (arr == null || arr.items.size < 4) return null
        val vals = FloatArray(4)
        for (i in 0..3) {
            val n = arr.items[i] as? PdfNumber ?: return null
            vals[i] = n.value.toFloat()
        }
        val w = abs(vals[2] - vals[0]); val h = abs(vals[3] - vals[1])
        if (w < .5f || h < .5f || w > 200_000f || h > 200_000f) return null
        return vals
    }
    val crop = parse(page.dict["CropBox"] as? PdfArray)
    if (crop != null) return crop
    return parse(page.dict["MediaBox"] as? PdfArray)
        ?: floatArrayOf(0f, 0f, 612f, 792f)
}

internal fun displaySize(page: PdfPageEntry): Pair<Float, Float> {
    val b = visibleBox(page)
    val w = abs(b[2] - b[0]); val h = abs(b[3] - b[1])
    val r = PdfPool.normalizeRotation(page.rotation)
    return if (r == 90 || r == 270) h to w else w to h
}

internal fun displayToPdf(page: PdfPageEntry, dx: Float, dy: Float): Pair<Float, Float> {
    val b = visibleBox(page)
    val x0 = min(b[0], b[2]); val x1 = max(b[0], b[2])
    val y0 = min(b[1], b[3]); val y1 = max(b[1], b[3])
    val w = x1 - x0; val h = y1 - y0
    return when (PdfPool.normalizeRotation(page.rotation)) {
        90 -> (x0 + dy) to (y0 + dx)
        180 -> (x1 - dx) to (y0 + dy)
        270 -> (x1 - dy) to (y1 - dx)
        else -> (x0 + dx) to (y1 - dy)
    }.also { _ -> if (w <= 0f || h <= 0f) Unit }
}
