package io.prism.pocket

import android.content.ContentResolver
import android.content.SharedPreferences
import android.graphics.Bitmap
import android.net.Uri
import android.provider.DocumentsContract as Documents
import java.io.File
import java.security.MessageDigest
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import org.json.JSONArray
import org.json.JSONObject

internal fun ContentResolver.identity(uri: Uri): String {
    val digest = MessageDigest.getInstance("SHA-256")
    requireNotNull(openInputStream(uri)).use { input ->
        val bytes = ByteArray(65536)
        while (true) {
            val n = input.read(bytes)
            if (n < 0) break
            digest.update(bytes, 0, n)
        }
    }
    return digest.digest().joinToString("") { "%02x".format(it) }
}

internal fun readingPacket(store: SharedPreferences, uri: Uri, hash: String, page: Int, image: Bitmap): ByteArray {
    val marks = JSONArray(store.getString(readerLayer(store,uri.toString(), page, image), "[]"))
    return JSONObject().put("version",1).put("sha256",hash).put("page",page+1)
        .put("marks",marks).toString().toByteArray()
}

internal fun restorePacket(store: SharedPreferences, uri: Uri, hash: String, folder: File,
                           pages: Int, render: (Int) -> Bitmap): Pair<Int,Boolean> {
    val file = folder.listFiles()?.filter {
        it.name.startsWith("PRISM-$hash-") && it.name.endsWith(".prismread") && it.length() in 1..262144
    }?.maxByOrNull { it.lastModified() } ?: error("No matching handoff in Incoming")
    val doc = JSONObject(file.readText())
    require(doc.getInt("version")==1 && doc.getString("sha256")==hash)
    val index = doc.getInt("page") - 1
    require(index in 0 until pages)
    val marks = doc.getJSONArray("marks")
    validateMarks(marks,8192)
    val key = readerLayer(store,uri.toString(),index,render(index))
    val conflict = marks.length()>0 && store.contains(key)
    val edit = store.edit().putInt("reader.page.$uri", index)
    if (!conflict && marks.length()>0) edit.putString(key,marks.toString())
    check(edit.commit())
    return index to conflict
}

// Export only explicitly picked SAF documents. Do not unpack network input automatically.
internal fun ContentResolver.bundle(target: File, files: List<Uri>, tree: Uri?) {
    var count = 0
    var total = 0L
    fun safe(name: String): String {
        require(name.isNotEmpty() && !name.startsWith('.') && name.none { it=='/' || it=='\\' || it.isISOControl() })
        return name
    }
    ZipOutputStream(target.outputStream().buffered()).use { zip ->
        fun add(uri: Uri, path: String) {
            require(++count <= 4096)
            zip.putNextEntry(ZipEntry(path))
            requireNotNull(openInputStream(uri)).use { input ->
                val data = ByteArray(65536)
                while (true) {
                    val n = input.read(data)
                    if (n<0) break
                    total += n
                    require(total <= (2L shl 30))
                    zip.write(data,0,n)
                }
            }
            zip.closeEntry()
        }
        fun walk(root: Uri, id: String, path: String, depth: Int) {
            require(depth<=24 && ++count<=4096)
            val children = Documents.buildChildDocumentsUriUsingTree(root,id)
            val cols = arrayOf("document_id","_display_name","mime_type")
            requireNotNull(query(children, cols,null,null,null)).use { cursor ->
                while(cursor.moveToNext()) {
                    val child = cursor.getString(0)
                    val name = cursor.getString(1)
                    if (name.startsWith('.')) continue
                    val next = path + safe(name)
                    if (cursor.getString(2)==Documents.Document.MIME_TYPE_DIR) {
                        zip.putNextEntry(ZipEntry("$next/"))
                        zip.closeEntry()
                        walk(root,child,"$next/",depth+1)
                    } else add(Documents.buildDocumentUriUsingTree(root,child),next)
                }
            }
        }
        if (tree!=null) walk(tree,Documents.getTreeDocumentId(tree),"",0)
        else files.forEachIndexed { i, uri ->
            requireNotNull(query(uri,arrayOf("_display_name"),null,null,null)).use {
                require(it.moveToFirst())
                add(uri,"${i+1}/"+safe(it.getString(0)))
            }
        }
        require(count>0)
    }
}

internal fun validateObjects(rows: JSONArray) {
    require(rows.length() <= 256)
    var points = 0
    repeat(rows.length()) { i ->
        val o = rows.getJSONObject(i)
        require(o.getInt("t") in 5..11)
        val p = o.getJSONArray("p")
        require(p.length() in 2..4096 && p.length() % 2 == 0)
        points += p.length() / 2
        require(points <= 250000)
        for (k in 0 until p.length()) require(p.get(k) is Int && p.getInt(k) in 0..10000)
        require(o.getInt("c") in 0..6 && o.getInt("w") in 1..100 && o.getInt("o") in 10..100)
        require(o.getInt("f") in 0..1)
        require(o.getString("n").length <= 2000)
    }
}

internal fun validateMarks(marks: JSONArray, limit: Int) {
    var points = 0
    repeat(marks.length()) { i ->
        val line = marks.getJSONArray(i)
        require(line.length() >= 3 && line.length()%2==1 && line.get(0) is Boolean)
        points += line.length()/2
        require(points<=limit)
        for (k in 1 until line.length()) require(line.get(k) is Int && line.getInt(k) in 0..10000)
    }
}
