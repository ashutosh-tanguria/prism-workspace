package io.prism.pocket

import android.content.Context
import android.net.Uri
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.InputStream
import java.util.UUID
import java.util.zip.*

internal data class CardLink(val from: String, val to: String, val label: String = "",
    val id: String = UUID.randomUUID().toString()) {
    companion object {
        fun read(e: JSONObject, ids: Map<String,String>? = null): CardLink {
            fun endpoint(key: String) = e.getString(key).let { ids?.getValue(it) ?: it }
            return CardLink(endpoint("fromNode"), endpoint("toNode"),
                if (e.isNull("label")) "" else e.getString("label"),
                e.optString("id").ifBlank { UUID.randomUUID().toString() })
        }
    }
    fun json() = JSONObject().put("fromNode",from).put("toNode",to).put("id",id).put("label",label)
}

internal object SpaceBundle {
    private const val MAX_METADATA = 8 shl 20
    private const val MAX_CONTENT = 440L shl 20

    private fun assetName(path: String): String {
        val leaf = path.removePrefix("assets/")
        require(path.startsWith("assets/") && leaf.isNotEmpty() && !leaf.startsWith('.') &&
            leaf.toByteArray().size <= 240 && leaf.none { it.isISOControl() || it in "/\\:" }) { "Invalid Space asset" }
        return leaf
    }

    private fun transfer(input: InputStream, out: java.io.OutputStream, limit: Long): Long {
        val buffer = ByteArray(65536)
        var total = 0L
        while (true) {
            val n = input.read(buffer)
            if (n == -1) return total
            total += n
            require(total <= limit) { "Workspace exceeds the transfer limit" }
            out.write(buffer,0,n)
        }
    }

    suspend fun pack(context: Context, board: SpaceBoard): File {
        require(board.cards.size+board.ink.size <= 2048 && board.links.size <= 4096)
        val root = File(context.cacheDir,"share/${UUID.randomUUID()}").apply { mkdirs() }
        val output = File(root,safeFileName(board.name).take(80)+".prismspace")
        val nodes = JSONArray()
        val seen = mutableMapOf<String,String>()
        var left = MAX_CONTENT
        try {
            ZipOutputStream(output.outputStream().buffered()).use { zip ->
                for (card in board.cards) {
                    val node = JSONObject().put("id",card.id).put("x",card.x*140.0).put("y",card.y*110.0)
                        .put("width",card.width*140.0).put("height",card.height*110.0)
                        .put("title",card.title).put("prismCollection",card.groupId).put("locked",card.locked)
                        .put("color",card.color)
                    when (card.kind) {
                        SpaceCardKind.NOTE -> node.put("type","text").put("text",card.reference)
                        SpaceCardKind.FILE, SpaceCardKind.IMAGE, SpaceCardKind.SCAN -> {
                            val key = "${card.kind}:${card.reference}"
                            var path = seen[key]
                            if (path == null) {
                                val scan = if (card.kind == SpaceCardKind.SCAN)
                                    ScanStore(context).exportPdfFile(card.reference) else null
                                val name = safeFileName(card.title) + if (scan != null) ".pdf" else ""
                                path = "assets/${seen.size}-$name"
                                try {
                                    val input = scan?.inputStream() ?: context.contentResolver.openInputStream(Uri.parse(card.reference))
                                    requireNotNull(input) { "Relink ${card.title} before export" }.use {
                                        zip.putNextEntry(ZipEntry(path))
                                        left -= transfer(it,zip,left)
                                        zip.closeEntry()
                                    }
                                } finally { scan?.delete() }
                                seen[key] = path
                            }
                            node.put("type","file").put("file",path).put("prismPage",card.page+1)
                        }
                        else -> error("Export nested boards separately. This board has unsupported links.")
                    }
                    nodes.put(node)
                }
                board.ink.forEach { nodes.put(it) }
                val json = JSONObject().put("prismVersion",1).put("nodes",nodes)
                    .put("edges",JSONArray().also { a -> board.links.forEach { a.put(it.json()) } })
                val bytes = json.toString().toByteArray()
                require(bytes.size <= MAX_METADATA)
                zip.putNextEntry(ZipEntry("space.json"))
                zip.write(bytes)
                zip.closeEntry()
            }
            return output
        } catch (e: Exception) { root.deleteRecursively(); throw e }
    }

    fun unpack(context: Context, uri: Uri, name: String): SpaceBoard {
        val id = UUID.randomUUID().toString()
        val root = File(context.filesDir,"space-imports/$id")
        check(root.mkdirs())
        try {
            val files = mutableMapOf<String,File>()
            var metadata: ByteArray? = null
            var left = MAX_CONTENT
            ZipInputStream(requireNotNull(context.contentResolver.openInputStream(uri)).buffered()).use { zip ->
                while (true) {
                    val entry = zip.nextEntry ?: break
                    val key = entry.name
                    require(!entry.isDirectory)
                    if (key == "space.json") {
                        require(metadata == null)
                        metadata = DocumentImaging.readBounded(zip,MAX_METADATA)
                    } else {
                        require(files.size < 2048 && key !in files)
                        val file = File(root,assetName(key))
                        check(file.createNewFile())
                        file.outputStream().use { left -= transfer(zip,it,left) }
                        files[key] = file
                    }
                    zip.closeEntry()
                }
            }
            val json = JSONObject(requireNotNull(metadata).decodeToString(throwOnInvalidSequence=true))
            require(json.getInt("prismVersion") == 1)
            val nodes = json.getJSONArray("nodes")
            val edges = json.getJSONArray("edges")
            require(nodes.length() <= 2048 && edges.length() <= 4096)
            val cards = mutableListOf<SpaceCard>()
            val ink = mutableListOf<JSONObject>()
            val ids = mutableMapOf<String,String>()
            val used = mutableSetOf<String>()
            for (i in 0 until nodes.length()) {
                val n = nodes.getJSONObject(i)
                val key = n.getString("id")
                val fresh = UUID.randomUUID().toString()
                require(key.length in 1..128 && ids.put(key,fresh) == null)
                fun coord(field: String) = n.getDouble(field).also { require(it in -1e7..1e7) }.toFloat()
                val x = coord("x")/140f
                val y = coord("y")/110f
                if (n.has("prismInk")) {
                    val points = n.getJSONArray("prismInk")
                    require(points.length() in 2..65536 && points.length()%2 == 0)
                    for (j in 0 until points.length()) require(points.getDouble(j) in -1e7..1e7)
                    ink.add(JSONObject().put("id",fresh).put("type","text").put("text","")
                        .put("prismInk",points).put("marker",n.optInt("marker",0)).put("x",coord("x")).put("y",coord("y"))
                        .put("width",1).put("height",1))
                    continue
                }
                val card = when (n.getString("type")) {
                    "text" -> {
                        val text = n.getString("text")
                        require(text.toByteArray().size <= 65536)
                        SpaceCard(fresh,SpaceCardKind.NOTE,n.optString("title",text.take(48)),text.take(280),text)
                    }
                    "file" -> {
                        val path = n.getString("file")
                        used.add(path)
                        val file = requireNotNull(files[path]) { "Missing bundled resource" }
                        val page = n.optInt("prismPage",1).coerceIn(1,1000000)
                        val kind = if (mimeForName(file.name).startsWith("image/")) SpaceCardKind.IMAGE else SpaceCardKind.FILE
                        SpaceCard(fresh,kind,n.optString("title",file.name.substringAfter('-')),"Page $page",
                            Uri.fromFile(file).toString(), page-1)
                    }
                    else -> error("Unsupported card type")
                }
                val w = coord("width"); val h = coord("height")
                require(w in 1f..10000f && h in 1f..10000f)
                cards.add(card.copy(x=x,y=y,width=w/140f,height=h/110f,groupId=n.optString("prismCollection"),
                    locked=n.optBoolean("locked"),color=n.optInt("color",card.color)))
            }
            require(used.size == files.size)
            val links = List(edges.length()) { i ->
                val e = edges.getJSONObject(i)
                CardLink.read(e,ids)
            }
            val board = SpaceBoard(id,name.substringBeforeLast('.').take(100),cards,links=links,ink=ink)
            SpacesStore(context).importBoard(board)
            return board
        } catch (e: Exception) { root.deleteRecursively(); throw e }
    }
}
