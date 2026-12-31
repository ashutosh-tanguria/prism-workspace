package io.prism.pocket

import android.graphics.*
import android.text.Layout
import android.text.StaticLayout
import android.text.TextPaint
import android.util.Xml
import java.io.ByteArrayOutputStream
import java.io.InputStream
import java.util.zip.ZipInputStream
import org.xmlpull.v1.XmlPullParser

// Parse only the presentation parts we display. No external relationships, file
// extraction, scripting or desktop conversion. Bound both inflation and XML depth.
private class Part(val tag: String, val attrs: Map<String, String> = emptyMap()) {
    val children = mutableListOf<Part>()
    var value = ""
    operator fun get(name: String) = children.firstOrNull { it.tag == name }
    fun number(name: String) = attrs[name]?.toFloatOrNull()?.takeIf { it.isFinite() } ?: 0f
    fun fill() = this["solidFill"]?.get("srgbClr")?.attrs?.get("val")
        ?.takeIf { it.length == 6 }?.toIntOrNull(16)?.or(0xff000000.toInt())
}

private fun parsePart(bytes: ByteArray): Part {
    require(bytes.size <= 2 * 1024 * 1024)
    val xml = Xml.newPullParser()
    xml.setFeature(XmlPullParser.FEATURE_PROCESS_NAMESPACES, true)
    xml.setInput(bytes.inputStream(), null)
    val stack = mutableListOf(Part("root"))
    var nodes = 0
    while (true) {
        when (xml.nextToken()) {
            XmlPullParser.END_DOCUMENT -> return stack.first().children.single()
            XmlPullParser.DOCDECL -> error("Document type unsupported")
            XmlPullParser.START_TAG -> {
                require(++nodes <= 24_000 && stack.size <= 64 && xml.attributeCount <= 128)
                val attrs = (0 until xml.attributeCount).associate { i ->
                    val rel = xml.getAttributeNamespace(i).orEmpty().endsWith("/relationships")
                    (if (rel) "rel:" else "") + xml.getAttributeName(i) to xml.getAttributeValue(i)
                }
                val part = Part(xml.name, attrs)
                stack.last().children.add(part)
                stack.add(part)
            }
            XmlPullParser.TEXT, XmlPullParser.CDSECT, XmlPullParser.ENTITY_REF -> {
                if (stack.last().tag == "t") stack.last().value += xml.text.orEmpty()
            }
            XmlPullParser.END_TAG -> stack.removeAt(stack.lastIndex)
        }
    }
}

private fun parts(input: InputStream): Map<String, ByteArray> {
    val result = mutableMapOf<String, ByteArray>()
    ZipInputStream(input.buffered()).use { zip ->
        val buffer = ByteArray(16384)
        var budget = 32 * 1024 * 1024
        var entries = 0
        while (true) {
            val entry = zip.nextEntry ?: break
            require(++entries <= 4096)
            val name = entry.name
            val keep = name == "ppt/presentation.xml" || name == "ppt/_rels/presentation.xml.rels" ||
                name.startsWith("ppt/slides/") || name.startsWith("ppt/media/")
            val sink = if (keep) ByteArrayOutputStream() else null
            while (true) {
                val n = zip.read(buffer)
                if (n < 0) break
                budget -= n
                require(budget >= 0 && n > 0)
                sink?.write(buffer, 0, n)
            }
            if (sink != null) require(result.put(name, sink.toByteArray()) == null)
        }
    }
    return result
}

private fun relationships(bytes: ByteArray?) = bytes?.let { parsePart(it).children }
    .orEmpty().filter { it.tag == "Relationship" && it.attrs["TargetMode"] != "External" }
    .associate { it.attrs.getValue("Id") to it.attrs.getValue("Target") }

internal class SlideDeck(input: InputStream) {
    private val files = parts(input)
    private val width: Float
    private val height: Float
    private val order: List<String>
    val count get() = order.size

    init {
        val doc = parsePart(files.getValue("ppt/presentation.xml"))
        val rels = relationships(files["ppt/_rels/presentation.xml.rels"])
        width = doc["sldSz"]?.number("cx") ?: 12_192_000f
        height = doc["sldSz"]?.number("cy") ?: 6_858_000f
        require(width in 100_000f..100_000_000f && height in 100_000f..100_000_000f)
        order = doc["sldIdLst"]!!.children.filter { it.tag == "sldId" }.map {
            val target = rels.getValue(it.attrs.getValue("rel:id")).removePrefix("/ppt/")
            require(target.matches(Regex("slides/[^/]+[.]xml")) && "ppt/$target" in files)
            target.substringAfter('/')
        }
        require(order.size in 1..2000)
    }

    fun render(index: Int, pixels: Int): Bitmap {
        val name = order[index]
        val doc = parsePart(files.getValue("ppt/slides/$name"))["cSld"]!!
        val rels = relationships(files["ppt/slides/_rels/$name.rels"])
        val scale = pixels / maxOf(width, height)
        val bitmap = Bitmap.createBitmap((width * scale).toInt().coerceAtLeast(1),
            (height * scale).toInt().coerceAtLeast(1), Bitmap.Config.ARGB_8888)
        val canvas = Canvas(bitmap)
        val bg = doc["bg"]?.get("bgPr")?.fill() ?: Color.WHITE
        canvas.drawColor(bg)
        var fallbackY = bitmap.height * .08f
        var pictures = 0
        for (shape in doc["spTree"]!!.children) {
            if (shape.tag !in listOf("sp", "pic", "cxnSp")) continue
            val style = shape["spPr"]
            val transform = style?.get("xfrm")
            val origin = transform?.get("off")
            val extent = transform?.get("ext")
            val left = origin?.number("x")?.times(scale) ?: bitmap.width * .07f
            val top = origin?.number("y")?.times(scale) ?: fallbackY
            val w = extent?.number("cx")?.times(scale) ?: bitmap.width * .86f
            val h = extent?.number("cy")?.times(scale) ?: bitmap.height - top
            if (w !in 1f..pixels * 4f || h !in 1f..pixels * 4f) continue
            val rect = RectF(left, top, left + w, top + h)
            style?.fill()?.let { color ->
                val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply { this.color = color }
                if (style["prstGeom"]?.attrs?.get("prst") == "ellipse") canvas.drawOval(rect, paint)
                else canvas.drawRect(rect, paint)
            }
            val id = shape["blipFill"]?.get("blip")?.attrs?.get("rel:embed")
            if (id != null && ++pictures <= 64) {
                val target = rels[id]?.removePrefix("../")?.removePrefix("/ppt/") ?: continue
                if (!target.startsWith("media/")) continue
                val data = files["ppt/$target"] ?: continue
                val opts = BitmapFactory.Options().apply { inJustDecodeBounds = true }
                BitmapFactory.decodeByteArray(data, 0, data.size, opts)
                if (opts.outWidth !in 1..32_768 || opts.outHeight !in 1..32_768) continue
                while (maxOf(opts.outWidth, opts.outHeight) / opts.inSampleSize.coerceAtLeast(1) > pixels)
                    opts.inSampleSize = opts.inSampleSize.coerceAtLeast(1) * 2
                opts.inJustDecodeBounds = false
                BitmapFactory.decodeByteArray(data, 0, data.size, opts)?.let {
                    canvas.drawBitmap(it, null, rect, Paint(Paint.FILTER_BITMAP_FLAG))
                    it.recycle()
                }
            }
            val text = shape["txBody"] ?: continue
            val title = shape["nvSpPr"]?.get("nvPr")?.get("ph")?.attrs?.get("type") in listOf("title", "ctrTitle")
            canvas.save()
            canvas.clipRect(rect)
            canvas.translate(left + 6f, top + 4f)
            var y = 0f
            for (p in text.children.filter { it.tag == "p" }) {
                if (y >= h) break
                val content = p.children.joinToString("") {
                    if (it.tag == "br") "\n" else it["t"]?.value.orEmpty()
                }.take(8192)
                val props = p["r"]?.get("rPr") ?: p["pPr"]?.get("defRPr")
                val size = props?.number("sz")?.takeIf { it > 0 } ?: if (title) 3400f else 2000f
                val paint = TextPaint(Paint.ANTI_ALIAS_FLAG).apply {
                    textSize = (size * 127f * scale).coerceIn(5f, pixels * .25f)
                    isFakeBoldText = props?.attrs?.get("b") == "1" || title
                    color = props?.fill() ?: if (Color.luminance(style?.fill() ?: bg) < .35f) Color.WHITE else Color.BLACK
                }
                val align = when (p["pPr"]?.attrs?.get("algn")) {
                    "ctr" -> Layout.Alignment.ALIGN_CENTER
                    "r" -> Layout.Alignment.ALIGN_OPPOSITE
                    else -> Layout.Alignment.ALIGN_NORMAL
                }
                val layout = StaticLayout.Builder.obtain(content, 0, content.length, paint, (w.toInt() - 12).coerceAtLeast(1))
                    .setAlignment(align).setMaxLines(128).setIncludePad(false).build()
                layout.draw(canvas)
                val advance = layout.height + paint.textSize * .2f
                canvas.translate(0f, advance)
                y += advance
            }
            canvas.restore()
            if (origin == null) fallbackY = top + y + bitmap.height * .04f
        }
        return bitmap
    }
}
