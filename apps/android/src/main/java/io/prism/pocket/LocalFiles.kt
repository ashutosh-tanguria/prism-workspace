package io.prism.pocket

import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import java.io.File
import java.io.InputStream
import java.util.UUID

/** Publish only complete files. Concurrent imports and restores must never replace a namesake. */
internal object LocalFiles {
    fun replace(file: File, bytes: ByteArray) {
        val tmp = File.createTempFile(".pending-", ".part", file.parentFile)
        try {
            tmp.outputStream().use { it.write(bytes); it.fd.sync() }
            java.nio.file.Files.move(tmp.toPath(), file.toPath(),
                java.nio.file.StandardCopyOption.ATOMIC_MOVE, java.nio.file.StandardCopyOption.REPLACE_EXISTING)
        } finally { tmp.delete() }
    }

    fun copy(dir: File, name: String, input: InputStream): File {
        dir.mkdirs()
        val pending = File.createTempFile(".incoming-", ".part", dir)
        try {
            pending.outputStream().use { out ->
                input.copyTo(out)
                out.fd.sync()
            }
            return move(pending, dir, safeFileName(name))
        } finally { pending.delete() }
    }

    @Synchronized
    private fun move(source: File, dir: File, name: String): File {
        check(dir.isDirectory || dir.mkdirs())
        val stem = name.substringBeforeLast('.')
        val suffix = name.removePrefix(stem)
        for (i in 0..9999) {
            val target = File(dir, if (i == 0) name else "$stem ($i)$suffix")
            if (target.exists()) continue
            try {
                java.nio.file.Files.move(source.toPath(), target.toPath())
                return target
            } catch (_: java.nio.file.FileAlreadyExistsException) { continue }
        }
        error("Choose a different file name")
    }

    fun import(context: Context, uri: Uri): File {
        val cr = context.contentResolver
        val name = cr.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)
            ?.use { if (it.moveToFirst()) it.getString(0) else null } ?: "Import"
        return requireNotNull(cr.openInputStream(uri)).use { copy(File(context.filesDir, "Incoming"), name, it) }
    }

    fun trash(context: Context, file: File, restore: Boolean): File {
        val base = context.filesDir.canonicalFile
        val src = file.canonicalFile
        val root = if (restore) src.parentFile?.parentFile else src.parentFile
        require(src.isFile && root?.name in listOf("Incoming", "exports"))
        require(root?.parentFile == if (restore) File(base, "Trash") else base)
        val dest = if (restore) File(base, root!!.name)
            else File(base, "Trash/${root!!.name}/${UUID.randomUUID()}")
        return move(src, dest, src.name).also { if (restore) src.parentFile?.delete() }
    }
}
