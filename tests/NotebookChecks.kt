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
    println("Notebook editing and bounded import passed")
}
