package io.prism.pocket

import android.graphics.Bitmap
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.layout.*
import androidx.compose.material3.Text
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.*
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import kotlin.math.*

internal data class PdfMarkBounds(val left: Float=.12f, val top: Float=.18f, val right: Float=.78f, val bottom: Float=.32f) {
    val width get() = right-left
    val height get() = bottom-top
    fun place(strokes: List<List<Offset>>) = strokes.map { line ->
        line.map { Offset(left+it.x*width,top+it.y*height) }
    }
}

@Composable
internal fun PdfPlacement(bitmap: Bitmap?, region: PdfMarkBounds, change: (PdfMarkBounds) -> Unit) {
    if (bitmap == null) return
    Text("Drag a rectangle on the page to position the mark")
    val image = remember(bitmap) { bitmap.asImageBitmap() }
    Canvas(Modifier.fillMaxWidth().heightIn(max=350.dp).aspectRatio(bitmap.width.toFloat()/bitmap.height)
        .pointerInput(bitmap) {
            var anchor = Offset.Zero
            fun fraction(p: Offset) = Offset((p.x/size.width).coerceIn(0f,1f),(p.y/size.height).coerceIn(0f,1f))
            detectDragGestures(onDragStart = { anchor = fraction(it) }) { event,_ ->
                event.consume()
                val point = fraction(event.position)
                val box = PdfMarkBounds(min(anchor.x,point.x),min(anchor.y,point.y),max(anchor.x,point.x),max(anchor.y,point.y))
                if (box.width >= .01f && box.height >= .01f) change(box)
            }
        }) {
        drawImage(image,dstSize=IntSize(size.width.roundToInt(),size.height.roundToInt()))
        val pos = Offset(region.left*size.width, region.top*size.height)
        val extent = Size(region.width*size.width, region.height*size.height)
        drawRect(Color(0x333568EF),pos,extent)
        drawRect(Color(0xFF3568EF),pos,extent,style=Stroke(2.dp.toPx()))
    }
}
