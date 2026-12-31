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
import kotlin.math.cos
import kotlin.math.sin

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

// Keep the equation readable when the deck has no raster fallback.
private fun Part.plain(): String = when(tag) {
    "t" -> value
    "br" -> "\n"
    "tab" -> "\t"
    "f" -> "("+this["num"]?.plain().orEmpty()+")/("+this["den"]?.plain().orEmpty()+")"
    "sup" -> "^("+children.joinToString("") { it.plain() }+")"
    "sub" -> "_("+children.joinToString("") { it.plain() }+")"
    "rad" -> "√("+this["e"]?.plain().orEmpty()+")"
    "nary" -> {
        val chr = this["naryPr"]?.attrs?.get("chr")?.let {
            when(it) { "∫" -> "∫"; "∏" -> "∏"; "∮" -> "∮"; "⋃" -> "⋃"; "⋂" -> "⋂"; else -> "∑" }
        } ?: "∑"
        fun inner(part: Part?) = part?.children?.joinToString("") { it.plain() }.orEmpty()
        chr + (this["sub"]?.let { "_(" + inner(it) + ")" }.orEmpty()) +
            (this["sup"]?.let { "^(" + inner(it) + ")" }.orEmpty()) +
            (this["e"]?.let { " (" + inner(it) + ")" }.orEmpty())
    }
    "d" -> {
        val prst = this["dPr"]
        val beg = prst?.attrs?.get("begChr") ?: "("
        val end = prst?.attrs?.get("endChr") ?: ")"
        beg + children.filter { it.tag=="e" }.joinToString("") { it.plain() } + end
    }
    "func" -> (this["fName"]?.plain().orEmpty()) + (this["e"]?.let { "(" + it.plain() + ")" }.orEmpty())
    "acc" -> (this["accPr"]?.attrs?.get("chr").orEmpty()) + (this["e"]?.let { "(" + it.plain() + ")" }.orEmpty())
    "bar" -> "‾" + (this["e"]?.let { "(" + it.plain() + ")" }.orEmpty())
    "limLow" -> (this["e"]?.plain().orEmpty()) + (this["lim"]?.let { "_(" + it.plain() + ")" }.orEmpty())
    "limUpp" -> (this["e"]?.plain().orEmpty()) + (this["lim"]?.let { "^(" + it.plain() + ")" }.orEmpty())
    "eqArr" -> children.filter { it.tag=="e" }.joinToString(" ; ") { it.plain() }
    "m" -> if (children.any { it.tag=="mr" })
        children.filter { it.tag=="mr" }.joinToString(" ; ") { row ->
            row.children.filter { it.tag=="e" }.joinToString(", ") { it.plain() }
        }
    else children.joinToString("") { it.plain() }
    else -> children.joinToString("") { it.plain() }
}

private data class Placement(val shape: Part,val x: Float,val y: Float,val sx: Float,val sy: Float)
private fun Part.flatten(into: MutableList<Placement>, x: Float, y: Float, sx: Float, sy: Float) {
    for (child in children) {
        if (child.tag!="grpSp") {
            if (child.tag in listOf("sp","pic","cxnSp","graphicFrame")) into.add(Placement(child,x,y,sx,sy))
            continue
        }
        val frame = child["grpSpPr"]?.get("xfrm") ?: continue
        val off = frame["off"] ?: continue
        val ext = frame["ext"] ?: continue
        val origin = frame["chOff"] ?: continue
        val size = frame["chExt"] ?: continue
        val dx = sx*ext.number("cx")/size.number("cx")
        val dy = sy*ext.number("cy")/size.number("cy")
        if (dx.isFinite() && dy.isFinite()) child.flatten(into,
            x+off.number("x")*sx-origin.number("x")*dx,y+off.number("y")*sy-origin.number("y")*dy,dx,dy)
    }
}

private fun Canvas.table(table: Part, rect: RectF, scale: Float) {
    val rows = table.children.filter { it.tag=="tr" }
    val widths = table["tblGrid"]?.children?.map { it.number("w").coerceAtLeast(1f) } ?: return
    val height = rows.sumOf { it.number("h").coerceAtLeast(1f).toDouble() }.toFloat()
    val width = widths.sum()
    val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    var top = rect.top
    for ((i,row) in rows.withIndex()) {
        val bottom = top+rect.height()*row.number("h").coerceAtLeast(1f)/height
        var left = rect.left
        for ((j,cell) in row.children.filter { it.tag=="tc" }.take(widths.size).withIndex()) {
            val right = left+rect.width()*widths[j]/width
            val fill = cell["tcPr"]?.fill() ?: if (i==0) 0xff324965.toInt() else if (i%2==0) 0xffe8eff7.toInt() else Color.WHITE
            paint.color=fill
            drawRect(left,top,right,bottom,paint)
            paint.color=0x558592a4
            drawLine(left,top,left,bottom,paint)
            drawLine(left,top,right,top,paint)
            val body = cell["txBody"]
            val content = body?.children?.filter { it.tag=="p" }?.joinToString("\n") { it.plain() }.orEmpty().take(4096)
            if (content.isNotEmpty() && right-left>4 && bottom-top>4) {
                val font = TextPaint(Paint.ANTI_ALIAS_FLAG).apply {
                    color=if (Color.luminance(fill)<.36f) Color.WHITE else Color.BLACK
                    textSize=minOf(1600f*127f*scale,(bottom-top)*.65f).coerceAtLeast(4f)
                    isFakeBoldText=i==0
                }
                save()
                clipRect(left,top,right,bottom)
                translate(left+3,top+2)
                StaticLayout.Builder.obtain(content,0,content.length,font,(right-left-6).toInt().coerceAtLeast(1))
                    .setIncludePad(false).setMaxLines(32).build().draw(this)
                restore()
            }
            left=right
        }
        top=bottom
    }
}

private fun slidePath(prst: String, r: RectF): Path? {
    val path = Path()
    val x = r.left; val y = r.top; val w = r.width(); val h = r.height()
    fun m(u: Float, v: Float) = path.moveTo(x + u * w, y + v * h)
    fun l(u: Float, v: Float) = path.lineTo(x + u * w, y + v * h)
    when (prst) {
        "rect" -> { m(0f, 0f); l(1f, 0f); l(1f, 1f); l(0f, 1f) }
        "triangle" -> { m(.5f, 0f); l(1f, 1f); l(0f, 1f) }
        "rtTriangle" -> { m(0f, 0f); l(0f, 1f); l(1f, 1f) }
        "can" -> {
            val ry = minOf(h * .09f, h / 2)
            path.moveTo(x, y + ry)
            path.arcTo(RectF(x, y, x + w, y + 2 * ry), 180f, 180f, false)
            path.lineTo(x + w, y + h - ry)
            path.arcTo(RectF(x, y + h - 2 * ry, x + w, y + h), 0f, 180f, false)
        }
        "document" -> {
            m(0f, 0f); l(1f, 0f); l(1f, .82f)
            path.cubicTo(x + .75f * w, y + h * 1.02f, x + .25f * w, y + .68f * h, x, y + .9f * h)
        }
        "diamond" -> { m(.5f, 0f); l(1f, .5f); l(.5f, 1f); l(0f, .5f) }
        "parallelogram" -> { m(.25f, 0f); l(1f, 0f); l(.75f, 1f); l(0f, 1f) }
        "trapezoid" -> { m(.25f, 0f); l(.75f, 0f); l(1f, 1f); l(0f, 1f) }
        "pentagon" -> { m(.5f, 0f); l(1f, .38f); l(.81f, 1f); l(.19f, 1f); l(0f, .38f) }
        "hexagon" -> { m(.25f, 0f); l(.75f, 0f); l(1f, .5f); l(.75f, 1f); l(.25f, 1f); l(0f, .5f) }
        "octagon" -> { m(.29f, 0f); l(.71f, 0f); l(1f, .29f); l(1f, .71f); l(.71f, 1f); l(.29f, 1f); l(0f, .71f); l(0f, .29f) }
        "rightArrow" -> { m(0f, .3f); l(.65f, .3f); l(.65f, 0f); l(1f, .5f); l(.65f, 1f); l(.65f, .7f); l(0f, .7f) }
        "leftArrow" -> { m(1f, .3f); l(.35f, .3f); l(.35f, 0f); l(0f, .5f); l(.35f, 1f); l(.35f, .7f); l(1f, .7f) }
        "upArrow" -> { m(.3f, 1f); l(.3f, .35f); l(0f, .35f); l(.5f, 0f); l(1f, .35f); l(.7f, .35f); l(.7f, 1f) }
        "downArrow" -> { m(.3f, 0f); l(.3f, .65f); l(0f, .65f); l(.5f, 1f); l(1f, .65f); l(.7f, .65f); l(.7f, 0f) }
        "chevron" -> { m(0f, 0f); l(.75f, 0f); l(1f, .5f); l(.75f, 1f); l(0f, 1f); l(.25f, .5f) }
        "homePlate" -> { m(0f, 0f); l(.8f, 0f); l(1f, .5f); l(.8f, 1f); l(0f, 1f) }
        "plus" -> { m(.35f, 0f); l(.65f, 0f); l(.65f, .35f); l(1f, .35f); l(1f, .65f); l(.65f, .65f); l(.65f, 1f); l(.35f, 1f); l(.35f, .65f); l(0f, .65f); l(0f, .35f); l(.35f, .35f) }
        "star5" -> {
            for (i in 0 until 10) {
                val a = -Math.PI / 2 + i * Math.PI / 5
                val rr = if (i % 2 == 1) .21f else .5f
                val px = x + w * (.5f + rr * cos(a).toFloat())
                val py = y + h * (.5f + rr * sin(a).toFloat())
                if (i == 0) path.moveTo(px, py) else path.lineTo(px, py)
            }
        }
        else -> return null
    }
    path.close()
    return path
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

internal interface Deck {
    val count: Int
    fun render(index: Int, pixels: Int): Bitmap
}

internal class SlideDeck(input: InputStream) : Deck {
    private val files = parts(input)
    private val width: Float
    private val height: Float
    private val order: List<String>
    override val count get() = order.size
    fun text(index: Int): String = parsePart(files.getValue("ppt/slides/${order[index]}"))["cSld"]?.plain().orEmpty()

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

    override fun render(index: Int, pixels: Int): Bitmap {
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
        val shapes = mutableListOf<Placement>()
        doc["spTree"]!!.flatten(shapes,0f,0f,scale,scale)
        for ((shape,x,groupY,sx,sy) in shapes) {
            val style = shape["spPr"]
            val transform = style?.get("xfrm") ?: shape["xfrm"]
            val origin = transform?.get("off")
            val extent = transform?.get("ext")
            val left = origin?.number("x")?.let { x+it*sx } ?: bitmap.width * .07f
            val top = origin?.number("y")?.let { groupY+it*sy } ?: fallbackY
            val w = extent?.number("cx")?.times(sx) ?: bitmap.width * .86f
            val h = extent?.number("cy")?.times(sy) ?: bitmap.height - top
            if (!left.isFinite() || !top.isFinite() || w !in 0f..pixels * 4f || h !in 0f..pixels * 4f) continue
            val geom = style?.get("prstGeom")?.attrs?.get("prst")
            if (shape.tag=="cxnSp" || geom=="line" || geom?.contains("Connector")==true) {
                val line = style?.get("ln")
                val sw = ((line?.number("w") ?: 0f)*scale).coerceIn(1.5f,48f)
                val stroke = Paint(Paint.ANTI_ALIAS_FLAG).apply {
                    strokeWidth = sw
                    strokeCap = Paint.Cap.ROUND
                    strokeJoin = Paint.Join.ROUND
                    color = line?.fill() ?: Color.DKGRAY
                }
                val fh = transform?.attrs?.get("flipH") in listOf("1", "true")
                val fv = transform?.attrs?.get("flipV") in listOf("1", "true")
                val ax = if (fh) left+w else left
                val ay = if (fv) top+h else top
                val bx = if (fh) left else left+w
                val by = if (fv) top else top+h
                val route = when {
                    geom?.startsWith("bent")==true -> 1
                    geom?.startsWith("curved")==true -> 2
                    else -> 0
                }
                var endA = kotlin.math.atan2((by - ay).toDouble(), (bx - ax).toDouble())
                var startA = kotlin.math.atan2((ay - by).toDouble(), (ax - bx).toDouble())
                val path = Path()
                path.moveTo(ax, ay)
                when (route) {
                    1 -> {
                        path.lineTo(bx, ay); path.lineTo(bx, by)
                        endA = kotlin.math.atan2((by - ay).toDouble(), 0.0)
                        startA = kotlin.math.atan2(0.0, (ax - bx).toDouble())
                    }
                    2 -> {
                        val mx = (ax + bx) / 2
                        path.cubicTo(mx, ay, mx, by, bx, by)
                        endA = kotlin.math.atan2(0.0, (bx - mx).toDouble())
                        startA = kotlin.math.atan2(0.0, (ax - mx).toDouble())
                    }
                    else -> path.lineTo(bx, by)
                }
                canvas.drawPath(path, stroke)
                fun arrow(px: Float, py: Float, angle: Double) {
                    val head = maxOf(6f*scale, 4f*sw)
                    for (j in intArrayOf(-1, 1)) canvas.drawLine(px, py,
                        px - head * cos(angle + j * .52).toFloat(),
                        py - head * sin(angle + j * .52).toFloat(), stroke)
                }
                val has = { tag: String -> line?.children?.any {
                    it.tag == tag && !it.attrs["type"].isNullOrEmpty() && it.attrs["type"] != "none"
                } == true }
                if (has("tailEnd")) arrow(bx, by, endA)
                if (has("headEnd")) arrow(ax, ay, startA)
                continue
            }
            if (w<1 || h<1) continue
            val rect = RectF(left, top, left + w, top + h)
            val table = shape["graphic"]?.get("graphicData")?.get("tbl")
            if (table!=null) { canvas.table(table,rect,scale); continue }
            style?.fill()?.let { color ->
                val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply { this.color = color }
                val path = geom?.let { slidePath(it, rect) }
                when {
                    geom == "ellipse" -> canvas.drawOval(rect, paint)
                    geom == "roundRect" -> {
                        val radius = minOf(w, h) * .12f
                        canvas.drawRoundRect(rect, radius, radius, paint)
                    }
                    path != null -> canvas.drawPath(path, paint)
                    else -> canvas.drawRect(rect, paint)
                }
                val outline = style["ln"]
                val ink = outline?.fill()
                if (ink != null) {
                    val stroke = Paint(Paint.ANTI_ALIAS_FLAG).apply {
                        this.color = ink
                        this.style = Paint.Style.STROKE
                        this.strokeWidth = ((outline?.number("w") ?: 0f)*scale).coerceIn(1f,48f)
                    }
                    when {
                        geom == "ellipse" -> canvas.drawOval(rect, stroke)
                        geom == "roundRect" -> {
                            val radius = minOf(w, h) * .12f
                            canvas.drawRoundRect(rect, radius, radius, stroke)
                        }
                        path != null -> canvas.drawPath(path, stroke)
                        else -> canvas.drawRect(rect, stroke)
                    }
                }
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
                val content = (if (p["pPr"]?.get("buChar")!=null) "• " else "") + p.plain().take(8192)
                val props = p["r"]?.get("rPr") ?: p["pPr"]?.get("defRPr")
                val size = props?.number("sz")?.takeIf { it > 0 } ?: if (title) 3400f else 2000f
                val paint = TextPaint(Paint.ANTI_ALIAS_FLAG).apply {
                    textSize = (size * 127f * scale).coerceIn(5f, pixels * .25f)
                    isFakeBoldText = props?.attrs?.get("b") in listOf("1", "true") || title
                    textSkewX = if (props?.attrs?.get("i") in listOf("1", "true")) -.2f else 0f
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
