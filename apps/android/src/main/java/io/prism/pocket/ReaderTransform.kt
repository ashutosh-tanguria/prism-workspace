package io.prism.pocket

import kotlin.math.min

internal data class ReaderTransform(val zoom: Float = 1f, val x: Float = 0f, val y: Float = 0f)

/** Viewport coordinates: keep the document point below the gesture centroid stable. */
internal fun transformReader(
    previous: ReaderTransform, viewportWidth: Float, viewportHeight: Float, imageRatio: Float,
    centroidX: Float, centroidY: Float, panX: Float, panY: Float, factor: Float
): ReaderTransform {
    if (viewportWidth <= 0 || viewportHeight <= 0 || imageRatio <= 0 || factor <= 0 ||
        !viewportWidth.isFinite() || !viewportHeight.isFinite() || !imageRatio.isFinite() ||
        !factor.isFinite() || !centroidX.isFinite() || !centroidY.isFinite() ||
        !panX.isFinite() || !panY.isFinite()) return previous
    val next = (previous.zoom * factor).coerceIn(.5f, 6f)
    val relative = next / previous.zoom
    val baseWidth = min(viewportWidth, viewportHeight * imageRatio)
    val baseHeight = baseWidth / imageRatio
    val limitX = ((baseWidth * next - viewportWidth) / 2).coerceAtLeast(0f)
    val limitY = ((baseHeight * next - viewportHeight) / 2).coerceAtLeast(0f)
    val cx = centroidX - viewportWidth / 2
    val cy = centroidY - viewportHeight / 2
    return ReaderTransform(next,
        (cx - (cx - previous.x) * relative + panX).coerceIn(-limitX, limitX),
        (cy - (cy - previous.y) * relative + panY).coerceIn(-limitY, limitY))
}

/** Release a horizontal, single-pointer page drag only beyond a deliberate threshold. */
internal fun pageAfterDrag(page: Int, count: Int, width: Float, dx: Float, dy: Float): Int {
    if (page !in 0 until count || width <= 0f || !width.isFinite() || !dx.isFinite() || !dy.isFinite())
        return page
    if (kotlin.math.abs(dx) < width * .17f || kotlin.math.abs(dx) <= kotlin.math.abs(dy) * 1.3f)
        return page
    return (page + if (dx < 0) 1 else -1).coerceIn(0, count - 1)
}
