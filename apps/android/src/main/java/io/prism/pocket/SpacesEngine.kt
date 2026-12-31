package io.prism.pocket

import android.content.Context
import android.net.Uri
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.util.UUID

internal enum class SpaceCardKind { NOTE, FILE, SCAN, IMAGE, FOLDER, SPACE, LINK }

internal data class SpaceCard(
    val id: String,
    val kind: SpaceCardKind,
    var title: String,
    var subtitle: String = "",
    var reference: String = "",
    var page: Int = 0,
    var x: Float = 0f,
    var y: Float = 0f,
    var width: Float = 1.6f,
    var height: Float = 0.9f,
    var color: Int = 0xFF675394.toInt(),
    var locked: Boolean = false,
    var groupId: String = "",
    var updatedAt: Long = System.currentTimeMillis()
) {
    fun toJson(): JSONObject = JSONObject()
        .put("id", id).put("kind", kind.name).put("title", title).put("subtitle", subtitle)
        .put("reference", reference).put("page", page)
        .put("x", x.toDouble()).put("y", y.toDouble())
        .put("w", width.toDouble()).put("h", height.toDouble())
        .put("color", color).put("locked", locked).put("group", groupId).put("updatedAt", updatedAt)

    companion object {
        fun fromJson(o: JSONObject): SpaceCard = SpaceCard(
            id = o.optString("id").ifBlank { UUID.randomUUID().toString() },
            kind = runCatching { SpaceCardKind.valueOf(o.optString("kind", "NOTE")) }
                .getOrDefault(SpaceCardKind.NOTE),
            title = o.optString("title", "Untitled").take(160),
            subtitle = o.optString("subtitle", "").take(300),
            reference = o.optString("reference", ""),
            page = o.optInt("page", 0).coerceAtLeast(0),
            x = o.optDouble("x", 0.0).toFloat(), y = o.optDouble("y", 0.0).toFloat(),
            width = o.optDouble("w", 1.6).toFloat().coerceIn(1f/140, 72f),
            height = o.optDouble("h", .9).toFloat().coerceIn(1f/110, 91f),
            color = o.optInt("color", 0xFF675394.toInt()),
            locked = o.optBoolean("locked", false),
            groupId = o.optString("group", ""),
            updatedAt = o.optLong("updatedAt", System.currentTimeMillis())
        )
    }
}

internal data class SpaceBoard(
    val id: String,
    var name: String,
    var cards: List<SpaceCard>,
    val parentId: String = "",
    val links: List<CardLink> = emptyList(),
    val ink: List<JSONObject> = emptyList()
)

/**
 * Local, crash-safe Spaces 2.0 board store. Infinite canvas coordinates are kept
 * as abstract world units so boards stay portable across phone and desktop.
 */
internal class SpacesStore(private val context: Context) {
    private val file = File(context.filesDir, "spaces.json")
    companion object { private val lock = Any() }

    private fun readBoards(): MutableList<SpaceBoard> = synchronized(lock) {
        val root = if (!file.isFile) JSONObject() else try {
            JSONObject(file.readText()).also { it.getJSONArray("boards") }
        } catch (e: Exception) {
            val backup = File(file.parentFile, "spaces-recovery-${UUID.randomUUID()}.json")
            java.nio.file.Files.move(file.toPath(), backup.toPath())
            JSONObject()
        }
        decodeBoards(root)
    }

    private fun decodeBoards(root: JSONObject): MutableList<SpaceBoard> {
        val arr = root.optJSONArray("boards") ?: JSONArray()
        val out = ArrayList<SpaceBoard>()
        for (i in 0 until arr.length()) {
            val b = arr.optJSONObject(i) ?: continue
            val cards = ArrayList<SpaceCard>()
            val ca = b.optJSONArray("cards") ?: JSONArray()
            for (j in 0 until ca.length()) ca.optJSONObject(j)?.let { cards.add(SpaceCard.fromJson(it)) }
            out.add(SpaceBoard(b.optString("id", UUID.randomUUID().toString()),
                b.optString("name", "Space"), cards, b.optString("parent", ""),
                (b.optJSONArray("edges") ?: JSONArray()).let { edges ->
                    List(edges.length()) { CardLink.read(edges.getJSONObject(it)) }
                },
                (b.optJSONArray("ink") ?: JSONArray()).let { ink -> List(ink.length()) { ink.getJSONObject(it) } }))
        }
        if (out.isEmpty()) out.add(SpaceBoard("root", "My Space", emptyList()))
        return out
    }

    private fun encodeBoards(boards: List<SpaceBoard>): ByteArray {
        val root = JSONObject()
        val arr = JSONArray()
        for (b in boards) {
            arr.put(JSONObject().put("id", b.id).put("name", b.name).put("parent", b.parentId)
                .put("edges", JSONArray().also { edges -> b.links.forEach { edges.put(it.json()) } })
                .put("ink", JSONArray(b.ink))
                .put("cards", JSONArray().also { ca -> b.cards.forEach { ca.put(it.toJson()) } }))
        }
        root.put("boards", arr)
        root.put("version", 1)
        return root.toString().toByteArray()
    }

    private fun writeBoards(boards: List<SpaceBoard>) = LocalFiles.replace(file,encodeBoards(boards))

    private fun snapshot(id: String): File {
        require(id=="root" || UUID.fromString(id).toString()==id)
        return File(context.filesDir,"board-$id.snapshot")
    }

    fun saveSnapshot(id:String) = synchronized(lock) {
        val board = readBoards().single { it.id==id }
        LocalFiles.replace(snapshot(id),encodeBoards(listOf(board)))
    }

    fun restoreSnapshot(id:String):SpaceBoard = synchronized(lock) {
        val source=snapshot(id)
        require(source.isFile) { "Save a snapshot first" }
        val stored=decodeBoards(JSONObject(source.readText())).single()
        require(stored.id==id)
        val ids=stored.cards.associate { it.id to UUID.randomUUID().toString() }
        val copy=stored.copy(id=UUID.randomUUID().toString(),name="Recovered ${stored.name}",
            cards=stored.cards.map { it.copy(id=ids.getValue(it.id)) },
            links=stored.links.map { it.copy(from=ids.getValue(it.from),to=ids.getValue(it.to)) })
        importBoard(copy)
        copy
    }

    fun importBoard(board: SpaceBoard) = synchronized(lock) {
        val all = readBoards()
        require(all.none { it.id == board.id })
        writeBoards(all + board)
    }

    fun editBoard(id: String, change: (SpaceBoard) -> SpaceBoard) = synchronized(lock) {
        val all = readBoards()
        val index = all.indexOfFirst { it.id == id }
        require(index >= 0)
        all[index] = change(all[index])
        writeBoards(all)
    }

    fun boards(): List<SpaceBoard> = readBoards().toList()

    fun board(id: String): SpaceBoard = readBoards().firstOrNull { it.id == id } ?: readBoards().first()

    fun createBoard(name: String, parentId: String = ""): SpaceBoard = synchronized(lock) {
        val boards = readBoards()
        val board = SpaceBoard(UUID.randomUUID().toString(), name.take(100).ifBlank { "New Space" }, emptyList(), parentId)
        boards.add(board)
        writeBoards(boards)
        board
    }

    fun renameBoard(id: String, name: String) = synchronized(lock) {
        val boards = readBoards()
        boards.firstOrNull { it.id == id }?.name = name.take(100).ifBlank { "Space" }
        writeBoards(boards)
    }

    fun addCard(boardId: String, card: SpaceCard): SpaceCard = synchronized(lock) {
        val boards = readBoards()
        val board = requireNotNull(boards.firstOrNull { it.id == boardId }) { "Space unavailable" }
        val placed = card.copy(
            x = if (card.x == 0f) 0.4f + (board.cards.size % 4) * 1.9f else card.x,
            y = if (card.y == 0f) 0.4f + (board.cards.size / 4) * 1.2f else card.y)
        val next = board.cards + placed
        val index = boards.indexOfFirst { it.id == board.id }
        boards[index] = board.copy(cards = next)
        writeBoards(boards)
        placed
    }

    fun updateCard(boardId: String, card: SpaceCard) = synchronized(lock) {
        val boards = readBoards()
        val index = boards.indexOfFirst { it.id == boardId }
        if (index < 0) return@synchronized
        val board = boards[index]
        boards[index] = board.copy(cards = board.cards.map { if (it.id == card.id) card.copy(updatedAt = System.currentTimeMillis()) else it })
        writeBoards(boards)
    }

    fun removeCard(boardId: String, cardId: String) = synchronized(lock) {
        val boards = readBoards()
        val index = boards.indexOfFirst { it.id == boardId }
        if (index < 0) return@synchronized
        val board = boards[index]
        boards[index] = board.copy(cards = board.cards.filterNot { it.id == cardId },
            links = board.links.filterNot { it.from == cardId || it.to == cardId })
        writeBoards(boards)
    }

    fun addNote(boardId: String, title: String, body: String): SpaceCard =
        addCard(boardId, SpaceCard(UUID.randomUUID().toString(), SpaceCardKind.NOTE,
            title.ifBlank { "Note" }, subtitle = body.take(280), reference = body.take(4000)))

    fun addFile(boardId: String, uri: Uri, name: String, page: Int = 0): SpaceCard {
        val ext = name.substringAfterLast('.', "").lowercase()
        val kind = when {
            ext in setOf("jpg", "jpeg", "png", "webp", "gif", "bmp") -> SpaceCardKind.IMAGE
            else -> SpaceCardKind.FILE
        }
        return addCard(boardId, SpaceCard(UUID.randomUUID().toString(), kind, name.take(120),
            subtitle = "Page ${page + 1}", reference = uri.toString(), page = page))
    }

    fun addScan(boardId: String, session: ScanSession): SpaceCard {
        val preview = session.pages.firstOrNull()?.ocr?.text?.take(160).orEmpty()
        return addCard(boardId, SpaceCard(UUID.randomUUID().toString(), SpaceCardKind.SCAN,
            session.title.ifBlank { "Scan" },
            subtitle = "${session.pages.size} pages${if (preview.isNotBlank()) " · $preview" else ""}",
            reference = session.id, page = 0, color = 0xFF2F7D6D.toInt()))
    }
}
