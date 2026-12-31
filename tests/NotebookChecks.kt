package io.prism.pocket

fun main() {
    val h = NoteHistory("a")
    check(h.edit("ab", 10) == "a" && h.edit("abc", 300) == null)
    check(h.edit("", 350) == "abc")
    check(h.replay(false) == "" && h.text == "abc")
    check(h.replay(false) == "abc" && h.text == "a" && !h.canUndo)
    check(h.replay(true) == "a" && h.text == "abc")
    check(h.edit("new", 400, true) == "abc" && !h.canRedo)
    repeat(100) { h.edit("revision $it", 500L + it, true) }
    repeat(64) { check(h.replay(false) != null) }
    check(!h.canUndo)
    check(readNote("\uFEFFनमस्ते\n🪐".byteInputStream()) == "नमस्ते\n🪐")
    check(readNote("x".repeat(NOTE_LIMIT).byteInputStream()).length == NOTE_LIMIT)
    check(runCatching { readNote("x".repeat(NOTE_LIMIT + 1).byteInputStream()) }.isFailure)
    check(runCatching { readNote(byteArrayOf(-1).inputStream()) }.isFailure)
    check(runCatching { readNote("a\u0000b".byteInputStream()) }.isFailure)
    val db = mutableMapOf("notebook.previous.note" to "legacy", "note" to "current")
    fun save(previous: String, body: String, whenMs: Long, id: String = "note") {
        val edits = mutableMapOf<String, String?>(id to body)
        checkpoint(id, previous, whenMs, db::get) { k, v -> edits[k] = v }
        for ((k, v) in edits) if (v == null) db.remove(k) else db[k] = v
    }
    fun reopen() = readVersions("note", db.toMap()::get)
    check(reopen().single() == NoteVersion("legacy", 0))
    save("current", "", 20)
    save("", "🪐", 30)
    save("other", "unrelated", 35, "note.other")
    check(reopen().map { it.body } == listOf("", "current", "legacy"))
    val reopened = NoteHistory(db.getValue("note"))
    val before = reopened.edit(reopen().last().body, 40, separate = true)!!
    save(before, reopened.text, 40)
    check(db["note"] == "legacy" && reopen().first() == NoteVersion("🪐", 40))
    check(reopened.replay(false) == "legacy" && reopened.text == "🪐")
    repeat(15) { save("v$it", "v${it + 1}", 50L + it) }
    check(reopen().size == VERSION_SLOTS)
    save("v12", "different", 70)
    check(reopen().count { it.body == "v12" } == 1)
    for (c in "abc") save(c.toString().repeat(NOTE_LIMIT), "", 80)
    check(reopen().map { it.body.first() } == listOf('c', 'b'))
    check(readVersions("note.other", db::get).single() == NoteVersion("other", 35))
    println("Notebook editing, bounded import and durable version recovery passed")
}
