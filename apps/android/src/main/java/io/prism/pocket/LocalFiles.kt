package io.prism.pocket

import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import java.io.File
import java.io.InputStream
import java.util.UUID
import java.util.zip.ZipEntry
import java.util.zip.ZipInputStream
import java.util.zip.ZipOutputStream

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

    private fun relative(file: File, dir: File): List<String> {
        val source = file.canonicalFile
        require(source.isFile && source.toPath().startsWith(dir.canonicalFile.toPath()))
        return source.relativeTo(dir.canonicalFile).toPath().map { it.toString() }
    }

    private fun component(name: String): String {
        require(name.isNotBlank() && !name.startsWith('.') && name.toByteArray().size <= 240 &&
            name.none { it.isISOControl() || it in "/\\:" }) { "Invalid file or folder name" }
        return name
    }

    fun relocate(context: Context, file: File, folder: String, name: String = file.name): File {
        val root = File(context.filesDir,"Incoming")
        relative(file,root)
        val path = folder.trim('/').takeIf { it.isNotBlank() }?.split('/') ?: emptyList()
        require(path.size <= 16)
        val dest = path.fold(root) { parent,child -> File(parent,component(child)) }
        require(dest.canonicalFile.toPath().startsWith(root.canonicalFile.toPath()))
        val leaf = component(name)
        if (File(dest,leaf) == file) return file
        return move(file,dest,leaf)
    }

    fun trash(context: Context, file: File, restore: Boolean): File {
        val base = context.filesDir.canonicalFile
        val parts = relative(file,if (restore) File(base,"Trash") else base)
        require(parts.first() in listOf("Incoming","exports") && parts.size >= if (restore) 3 else 2)
        val root = if (restore) File(base,parts.first())
            else File(base,"Trash/${parts.first()}/${UUID.randomUUID()}")
        val dest = parts.drop(if (restore) 2 else 1).dropLast(1).fold(root) { dir,item -> File(dir,item) }
        require(dest.canonicalFile.toPath().startsWith(base.toPath()))
        return move(file,dest,file.name).also {
            if (restore) {
                var parent = file.parentFile
                repeat(parts.size-2) { parent?.delete(); parent = parent?.parentFile }
            }
        }
    }

    private const val MAX_BYTES = 440L shl 20
    private fun transfer(input: InputStream, out: java.io.OutputStream, remaining: Long): Long {
        val buffer = ByteArray(65536)
        var left = remaining
        while (true) {
            val count = input.read(buffer)
            if (count == -1) return left
            left -= count
            require(left >= 0) { "Archive exceeds 440 MiB expanded" }
            out.write(buffer,0,count)
        }
    }

    fun archive(context: Context, files: List<File>): File {
        require(files.size in 1..2048)
        val dir = File(context.filesDir,"exports").apply { mkdirs() }
        val tmp = File.createTempFile(".archive-", ".part",dir)
        try {
            var left = MAX_BYTES
            val names = mutableSetOf<String>()
            ZipOutputStream(tmp.outputStream().buffered()).use { zip ->
                files.forEach { file ->
                    require(file.isFile)
                    val name = component(file.name)
                    val ext = name.substringAfterLast('.', "")
                    val base = if (ext.isEmpty()) name else name.dropLast(ext.length+1)
                    val suffix = name.removePrefix(base)
                    var entry = name
                    var index = 1
                    while (!names.add(entry)) entry = component("$base (${index++})$suffix")
                    zip.putNextEntry(ZipEntry(entry))
                    file.inputStream().use { left = transfer(it,zip,left) }
                    zip.closeEntry()
                }
            }
            return move(tmp,dir,"Selection.zip")
        } finally { tmp.delete() }
    }

    fun extract(context: Context, archive: File): File {
        val dir = File(context.filesDir,"Incoming").apply { mkdirs() }
        val stage = File(dir,".extract-${UUID.randomUUID()}")
        check(stage.mkdir())
        try {
            var left = MAX_BYTES
            var count = 0
            var files = 0
            ZipInputStream(archive.inputStream().buffered()).use { zip ->
                while (true) {
                    val entry = zip.nextEntry ?: break
                    val path = entry.name.removeSuffix("/").split('/')
                    require(++count <= 2048 && path.size <= 16) { "Too many entries or folders" }
                    val target = path.fold(stage) { parent,item -> File(parent,component(item)) }
                    if (entry.isDirectory) {
                        require(zip.read() == -1)
                        check(target.mkdirs() || target.isDirectory)
                    } else {
                        target.parentFile?.mkdirs()
                        require(target.createNewFile()) { "Duplicate archive entry" }
                        target.outputStream().use { left = transfer(zip,it,left) }
                        files++
                    }
                    zip.closeEntry()
                }
            }
            require(files > 0) { "No files to extract" }
            return move(stage,dir,safeFileName(archive.nameWithoutExtension))
        } finally { if (stage.exists()) stage.deleteRecursively() }
    }
}
