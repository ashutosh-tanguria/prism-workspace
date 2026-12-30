package io.prism.pocket
import kotlin.math.abs
private fun near(a: Float, b: Float) = check(abs(a-b) < .01f) { "$a != $b" }
fun main() {
    val initial = ReaderTransform()
    val anchored = transformReader(initial, 1000f, 1000f, 1f, 750f, 250f, 0f, 0f, 2f)
    near(anchored.zoom, 2f); near(anchored.x, -250f); near(anchored.y, 250f)
    val reset = transformReader(anchored, 1000f, 1000f, 1f, 750f, 250f, 0f, 0f, .5f)
    near(reset.zoom, 1f); near(reset.x, 0f); near(reset.y, 0f)
    val tall = transformReader(initial, 1000f, 1000f, .5f, 500f, 500f, 1000f, 1000f, 2f)
    near(tall.x, 0f); near(tall.y, 500f)
    val out = transformReader(initial, 1000f, 1000f, 1f, 500f, 500f, 100f, 100f, .01f)
    near(out.zoom, .5f); near(out.x, 0f); near(out.y, 0f)
    check(transformReader(initial, 1000f, 1000f, 1f, 500f, 500f, Float.NaN, 0f, 2f) == initial)
    check(transformReader(initial, 1000f, 1000f, 1f, 500f, 500f, 0f, 0f, -2f) == initial)
    check(transformReader(initial, 0f, 1000f, 1f, 0f, 0f, 0f, 0f, 2f) == initial)
    check(transformReader(initial, 1000f, 1000f, 1f, 0f, 0f, 0f, 0f, Float.NaN) == initial)
}
