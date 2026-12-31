package io.prism.pocket

import java.io.InputStream
import java.nio.ByteBuffer
import java.util.ArrayDeque

internal const val NOTE_LIMIT = 65_536

// Group consecutive typing or backspaces. Keep paste, replacement, undo and
// recovery as separate actions so a large accidental deletion is recoverable.
internal class NoteHistory(initial: String) {
    private val past = ArrayDeque<String>()
    private val future = ArrayDeque<String>()
    private var changedAt = 0L
    private var direction = 0
    var text = initial
        private set
    val canUndo get() = past.isNotEmpty()
    val canRedo get() = future.isNotEmpty()

    private fun push(stack: ArrayDeque<String>) {
        stack.addFirst(text)
        while (stack.size > 64 || stack.size > 1 && stack.sumOf { it.length } > 256 * 1024)
            stack.removeLast()
    }

    // Return the recovery checkpoint only when starting a new edit group.
    fun edit(next: String, now: Long, separate: Boolean = false): String? {
        if (next == text) return null
        val delta = next.length - text.length
        val group = !separate && (delta == 1 || delta == -1) &&
            direction == delta && now - changedAt in 0L..750L
        val checkpoint = if (group) null else text
        if (!group) push(past)
        future.clear()
        changedAt = now
        direction = if (separate) 0 else delta
        text = next
        return checkpoint
    }

    fun replay(redo: Boolean): String? {
        val from = if (redo) future else past
        val previous = from.pollFirst() ?: return null
        val before = text
        push(if (redo) past else future)
        text = previous
        direction = 0
        return before
    }
}

internal fun readNote(input: InputStream): String {
    val bytes = ByteArray(4 * NOTE_LIMIT + 4)
    var used = 0
    while (used < bytes.size) {
        val n = input.read(bytes, used, bytes.size - used)
        if (n < 0) break
        require(n > 0)
        used += n
    }
    require(used < bytes.size)
    val text = Charsets.UTF_8.newDecoder().decode(ByteBuffer.wrap(bytes, 0, used)).toString()
        .removePrefix("\uFEFF")
    require(text.length <= NOTE_LIMIT && '\u0000' !in text)
    return text
}

// Slot zero stays readable by older Pocket builds. No delimiters in note text
// and no second copy of the most recent checkpoint in SharedPreferences.
internal const val VERSION_SLOTS = 8
internal fun versionKey(id: String, slot: Int) =
    if (slot == 0) "notebook.previous.$id" else "notebook.previous.$id.$slot"

internal data class NoteVersion(val body: String, val replacedAt: Long)

internal fun readVersions(id: String, read: (String) -> String?): List<NoteVersion> =
    (0 until VERSION_SLOTS).mapNotNull { slot ->
        val key = versionKey(id, slot)
        read(key)?.let { NoteVersion(it, read("$key.time")?.toLongOrNull() ?: 0L) }
    }

internal fun checkpoint(
    id: String, previous: String, now: Long,
    read: (String) -> String?, write: (String, String?) -> Unit
) {
    val retained = mutableListOf(NoteVersion(previous, now))
    var remaining = 2 * NOTE_LIMIT - previous.length
    for (version in readVersions(id, read)) {
        if (retained.size == VERSION_SLOTS) break
        if (version.body.length > remaining || retained.any { it.body == version.body }) continue
        retained.add(version)
        remaining -= version.body.length
    }
    repeat(VERSION_SLOTS) { slot ->
        val key = versionKey(id, slot)
        val version = retained.getOrNull(slot)
        write(key, version?.body)
        write("$key.time", version?.replacedAt?.toString())
    }
}
