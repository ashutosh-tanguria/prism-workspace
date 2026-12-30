package io.prism.pocket

import android.graphics.Bitmap
import androidx.compose.foundation.Image
import androidx.compose.foundation.gestures.*
import androidx.compose.foundation.layout.*
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.*
import kotlin.math.max

/** Single fingers belong to the list at fit. A pinch takes ownership until release. */
@Composable
internal fun ZoomPage(image: Bitmap, page: Int) {
    val ratio = image.width.toFloat() / image.height
    var view by remember(page, ratio) { mutableStateOf(ReaderTransform()) }
    Box(Modifier.fillMaxWidth().aspectRatio(ratio).clipToBounds()
        .pointerInput(page, ratio) {
            detectTapGestures(onDoubleTap = { point ->
                view = if (view.zoom > 1f) ReaderTransform() else transformReader(view,
                    size.width.toFloat(), size.height.toFloat(), ratio, point.x, point.y, 0f, 0f, 2f)
            })
        }
        .pointerInput(page, ratio) {
            awaitEachGesture {
                awaitFirstDown(requireUnconsumed = false)
                var captured = false
                do {
                    val event = awaitPointerEvent(PointerEventPass.Initial)
                    val fingers = event.changes.count { it.pressed }
                    if (fingers >= 2) captured = true
                    val pan = event.calculatePan()
                    if (!captured && view.zoom > 1f && pan.getDistance() > 0f) {
                        val limit = size.height * (view.zoom - 1f) / 2
                        captured = kotlin.math.abs(pan.x) > kotlin.math.abs(pan.y) ||
                            kotlin.math.abs(view.y + pan.y) < limit
                    }
                    if (captured && fingers > 0) {
                        val center = event.calculateCentroid(useCurrent = false)
                        val factor = max(event.calculateZoom(), 1f / view.zoom)
                        view = transformReader(view, size.width.toFloat(), size.height.toFloat(),
                            ratio, center.x, center.y, pan.x, pan.y, factor)
                        event.changes.forEach { it.consume() }
                    }
                } while (event.changes.any { it.pressed })
            }
        }) {
        Image(image.asImageBitmap(), "Page ${page+1}", Modifier.fillMaxSize().graphicsLayer {
            scaleX = view.zoom
            scaleY = view.zoom
            translationX = view.x
            translationY = view.y
        })
    }
}
