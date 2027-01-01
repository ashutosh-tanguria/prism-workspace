package io.prism.pocket

import android.app.job.*
import android.content.*
import android.net.Uri
import android.provider.DocumentsContract as Docs
import java.io.*
import java.net.*
import java.security.MessageDigest
import java.security.cert.X509Certificate
import javax.net.ssl.*
import org.json.*
import kotlinx.coroutines.*

private fun ByteArray.hex() = joinToString("") { "%02x".format(it) }
private fun File.sha(): String {
    val hash = MessageDigest.getInstance("SHA-256")
    inputStream().use { input ->
        val buf = ByteArray(65536)
        while (true) {
            val n = input.read(buf)
            if (n < 0) break
            hash.update(buf,0,n)
        }
    }
    return hash.digest().hex()
}

private fun validPath(name: String): Boolean {
    val parts = name.split('/')
    return parts.size <= 24 && name.toByteArray().size <= 2048 && parts.all { part ->
        part.isNotEmpty() && !part.startsWith('.') && part.toByteArray().size <= 255 &&
            part.none { it.isISOControl() || it in "\\:*?\"<>|" }
    }
}

private fun discover(pin: String): String? = runCatching {
    DatagramSocket().use { udp ->
        udp.broadcast = true
        udp.soTimeout = 800
        val query = ("PRISM?"+pin.take(16)).toByteArray()
        udp.send(DatagramPacket(query,query.size,InetAddress.getByName("255.255.255.255"),39471))
        val reply = DatagramPacket(ByteArray(128),128)
        udp.receive(reply)
        require(query.contentEquals(reply.data.copyOf(reply.length)))
        reply.address.hostAddress
    }
}.getOrNull()

// The invitation binds the exact leaf certificate before any credential is sent.
private fun connect(address: String, pin: String): SSLSocket {
    val trust = object : X509TrustManager {
        override fun getAcceptedIssuers() = emptyArray<X509Certificate>()
        override fun checkClientTrusted(chain: Array<X509Certificate>, auth: String) = error("Client only")
        override fun checkServerTrusted(chain: Array<X509Certificate>, auth: String) {
            val leaf = chain.first()
            leaf.checkValidity()
            if (MessageDigest.getInstance("SHA-256").digest(leaf.encoded).hex()!=pin)
                throw java.security.cert.CertificateException("Untrusted desktop")
        }
    }
    val tls = SSLContext.getInstance("TLS").apply { init(null,arrayOf<TrustManager>(trust),null) }
    val socket = tls.socketFactory.createSocket() as SSLSocket
    try {
        socket.soTimeout = 60000
        socket.connect(InetSocketAddress(address.substringBefore(':'),address.substringAfter(':',"39471").toInt()),4000)
        socket.startHandshake()
        return socket
    } catch (e: Exception) {
        socket.close()
        throw e
    }
}

private class Channel(socket: SSLSocket, val checkActive: () -> Unit) {
    val input = socket.inputStream.buffered()
    val output = socket.outputStream.buffered()
    fun send(obj: JSONObject) {
        output.write((obj.toString()+"\n").toByteArray())
        output.flush()
    }
    fun line(): String {
        val bytes = ByteArrayOutputStream()
        while (bytes.size() < 4194304) {
            val b = input.read()
            if (b < 0) throw EOFException("Peer disconnected")
            if (b==10) return bytes.toString("UTF-8")
            bytes.write(b)
        }
        error("Library response too large")
    }
    fun upload(request: JSONObject, file: File, hash: String) {
        send(request.put("op","put").put("hash",hash).put("size",file.length()))
        val offset = line().toLong()
        require(offset in 0..file.length())
        file.inputStream().use { source ->
            source.channel.position(offset)
            val buffer = ByteArray(65536)
            while (true) {
                checkActive()
                val n = source.read(buffer)
                if (n < 0) break
                output.write(buffer,0,n)
            }
        }
        output.flush()
        check(line()=="true")
    }
    fun download(request: JSONObject, file: File, hash: String, local: String) {
        file.parentFile!!.mkdirs()
        val part = File(file.parentFile,".part-$hash")
        val offset = part.length()
        send(request.put("op","get").put("offset",offset))
        var remaining = line().toLong().also { require(it in offset..(2L shl 30)) } - offset
        part.outputStreamAppend().use { out ->
            val buf = ByteArray(65536)
            while (remaining>0) {
                checkActive()
                val n = input.read(buf,0,minOf(remaining,buf.size.toLong()).toInt())
                if (n<0) throw EOFException()
                out.write(buf,0,n)
                remaining-=n
            }
            out.fd.sync()
        }
        if (part.sha()!=hash) { part.delete(); error("Transfer interrupted. Retry to restart.") }
        check(if (local.isEmpty()) !file.exists() else file.sha()==local)
        check(part.renameTo(file))
    }
    private fun File.outputStreamAppend() = FileOutputStream(this,true)
}

internal class Wireless(private val context: Context) {
    private val prefs = context.getSharedPreferences("local",0)
    private val config = context.getSharedPreferences("wireless",0)
    private val vault = PairingVault(config)
    val code get() = vault.pin
    val library get() = File(context.filesDir,"Libraries/"+code)
    val status get() = config.getString("status","Waiting for desktop").orEmpty()
    private val scheduler get() = context.getSystemService(JobScheduler::class.java)

    val scheduled get() = scheduler.getPendingJob(39471)!=null
    fun files() = library.walkTopDown().filter { it.isFile && !it.name.startsWith('.') }.sortedBy { it.path }.toList()

    fun queueCopy(file: File, name: String = file.name): File = synchronized(lock) {
        check(code.isNotEmpty()) { "Pair a desktop in Connect first" }
        val filter = SyncPaths(paths)
        require(filter.includes("Phone/${safeFileName(name)}")) {
            "Phone/$name is excluded. Update sync settings in Connect."
        }
        val target = File(library, "Phone")
        val copy = file.inputStream().use { LocalFiles.copy(target, name, it) }
        if (!filter.includes("Phone/${copy.name}")) {
            copy.delete()
            error("The new copy name is excluded. Include Phone in sync settings.")
        }
        ensureScheduled()
        copy
    }

    val paths get() = config.getString("syncPaths","").orEmpty()
    val unmetered get() = config.getBoolean("unmetered",false)
    private val network get() = context.getSystemService(android.net.ConnectivityManager::class.java)

    fun configure(paths: String, unmetered: Boolean) = synchronized(lock) {
        val rules = paths.lines().map(String::trim).filter(String::isNotBlank).distinct()
        require(rules.size <= 64 && rules.all(::validPath)) { "Enter up to 64 relative paths, without trailing slashes or hidden names" }
        check(config.edit().putString("syncPaths", rules.joinToString("\n"))
            .putBoolean("unmetered", unmetered).commit()) { "Could not save sync preferences" }
        scheduler.cancel(39471)
        ensureScheduled()
    }

    fun ensureScheduled() {
        if (code.isEmpty() || scheduled) return
        runCatching {
            scheduler.schedule(JobInfo.Builder(39471,ComponentName(context,WirelessJob::class.java))
                .setRequiredNetworkType(if (unmetered) JobInfo.NETWORK_TYPE_UNMETERED else JobInfo.NETWORK_TYPE_ANY).setPersisted(true).setPeriodic(900000L).build())
        }
    }

    fun pair(value: String) = synchronized(lock) {
        val parts = value.trim().split('|')
        require(parts.size==5 && parts[0]=="PS3" && parts.slice(2..3).all { it.matches(Regex("[a-f0-9]{64}")) })
        require(parts[1].isNotBlank() && value.length<=1024)
        check(code.isEmpty())
        val key = ByteArray(32).also { java.security.SecureRandom().nextBytes(it) }
        try { vault.save(value.trim(),key.hex()) } finally { key.fill(0) }
        // An OS scheduling restriction must never invalidate a saved credential.
        ensureScheduled()
    }

    private fun archivePending() {
        val pending = config.all.filterKeys { it.startsWith("pending:") }
        if (pending.isEmpty()) return
        TransferHistory(context).use { history ->
            for ((key,value) in pending) {
                val parts = (value as String).split('|')
                val file = File(backupDir(),parts.first())
                check(file.canonicalFile.parentFile == backupDir().canonicalFile)
                history.preserve(key.removePrefix("pending:"),file,parts[1])
            }
        }
    }

    private fun release(tree: String?) {
        if (tree == null) return
        val cr = context.contentResolver
        val grant = cr.persistedUriPermissions.find { it.uri.toString() == tree } ?: return
        val flags = (if (grant.isReadPermission) Intent.FLAG_GRANT_READ_URI_PERMISSION else 0) or
            (if (grant.isWritePermission) Intent.FLAG_GRANT_WRITE_URI_PERMISSION else 0)
        cr.releasePersistableUriPermission(grant.uri,flags)
    }

    fun forget() = synchronized(lock) {
        val old = config.getString("tree",null)
        archivePending()
        check(config.edit().clear().commit()) { "Could not clear pairing" }
        runCatching { vault.clearKey() }
        scheduler.cancel(39471)
        release(old)
    }

    fun select(tree: Uri) = synchronized(lock) {
        check(code.isNotEmpty())
        val old = config.getString("tree",null)
        if (old != tree.toString()) archivePending()
        val cr = context.contentResolver
        val granted = runCatching {
            cr.takePersistableUriPermission(tree,Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION)
            true
        }.isSuccess
        if (!granted) cr.takePersistableUriPermission(tree,Intent.FLAG_GRANT_READ_URI_PERMISSION)
        val edit = config.edit().putString("tree",tree.toString())
        if (old != tree.toString()) {
            // Document IDs and timestamps have meaning only under their original grant.
            for (key in config.all.keys) {
                if (key.substringBefore(':') in setOf("source","import","doc","stamp","pending")) edit.remove(key)
            }
        }
        check(edit.commit())
        if (old != tree.toString()) release(old)
    }

    // Import a selected SAF tree without following remote URIs.
    private fun collect(tree: Uri, root: File, filter: SyncPaths, checkActive: () -> Unit) {
        val cr = context.contentResolver
        var count = 0
        fun walk(id: String, prefix: String, depth: Int) {
            require(depth<=22)
            val children = Docs.buildChildDocumentsUriUsingTree(tree,id)
            requireNotNull(cr.query(children,arrayOf("document_id","_display_name","mime_type","last_modified","_size"),null,null,null)).use { c ->
                while(c.moveToNext()) {
                    checkActive()
                    require(++count<=8192)
                    val child = c.getString(0)
                    val name = c.getString(1) ?: continue
                    val path = prefix+name
                    if ('/' in name || !validPath(path)) continue
                    if (c.getString(2)==Docs.Document.MIME_TYPE_DIR) {
                        if (filter.traverse(path)) walk(child,"$path/",depth+1)
                        continue
                    }
                    if (!filter.includes(path)) continue
                    // Never import a provider file whose interrupted write is
                    // still awaiting restoration of its original bytes.
                    if (config.contains("pending:$path")) continue
                    val file = File(root,path)
                    val stamp = "$tree/$child/${c.getLong(3)}/${c.getLong(4)}"
                    if (c.getLong(3)>0 && config.getString("source:$path",null)==stamp && file.exists()) continue
                    file.parentFile!!.mkdirs()
                    val temp = File.createTempFile(".import",null,file.parentFile)
                    try {
                        requireNotNull(cr.openInputStream(Docs.buildDocumentUriUsingTree(tree,child))).use { src ->
                            temp.outputStream().use { dst ->
                                val buf = ByteArray(65536)
                                var total = 0L
                                while(true) {
                                    checkActive()
                                    val n = src.read(buf)
                                    if (n<0) break
                                    total+=n
                                    require(total<=(2L shl 30))
                                    dst.write(buf,0,n)
                                }
                            }
                        }
                        val hash = temp.sha()
                        if (hash!=config.getString("import:$path",null) || !file.exists()) {
                            if (file.exists() && file.sha()!=config.getString("import:$path",null) && file.sha()!=hash)
                                preserve(file,file.sha())
                            check(temp.renameTo(file))
                        }
                        config.edit().putString("source:$path",stamp).putString("import:$path",hash)
                            .putString("doc:$path",child).putString("stamp:$path",c.getLong(3).toString()).apply()
                    } finally { temp.delete() }
                }
            }
        }
        walk(Docs.getTreeDocumentId(tree),"Phone/",0)
    }

    // Write desktop edits back to the originally selected provider tree, but only
    // when the provider still holds the exact bytes imported on the last pass.
    private fun findChild(tree: Uri, parent: String, name: String, dir: Boolean): String? {
        val cr = context.contentResolver
        val children = Docs.buildChildDocumentsUriUsingTree(tree, parent)
        return cr.query(children, arrayOf("document_id", "_display_name", "mime_type"), null, null, null)?.use { c ->
            var found: String? = null
            while (c.moveToNext()) {
                if (c.getString(1) != name) continue
                val isDir = c.getString(2) == Docs.Document.MIME_TYPE_DIR
                if (isDir == dir) { found = c.getString(0); break }
            }
            found
        }
    }

    private fun ensureFolder(tree: Uri, parts: List<String>): String? {
        val cr = context.contentResolver
        var parent = Docs.getTreeDocumentId(tree)
        for (part in parts) {
            val existing = findChild(tree, parent, part, true)
            if (existing != null) { parent = existing; continue }
            val created = Docs.createDocument(cr, Docs.buildDocumentUriUsingTree(tree, parent),
                Docs.Document.MIME_TYPE_DIR, part) ?: return null
            parent = Docs.getDocumentId(created) ?: return null
        }
        return parent
    }

    private fun providerHash(cr: android.content.ContentResolver, uri: Uri): String {
        val md = MessageDigest.getInstance("SHA-256")
        requireNotNull(cr.openInputStream(uri)).use { input ->
            val buf = ByteArray(65536)
            var total = 0L
            while (true) {
                val n = input.read(buf)
                if (n < 0) break
                total += n
                require(total <= (2L shl 30))
                md.update(buf, 0, n)
            }
        }
        return md.digest().hex()
    }

    private fun backupDir() = File(context.filesDir, "provider-backups").apply { mkdirs() }

    private fun preserveBytes(file: File, backup: File, hash: String) {
        file.parentFile?.mkdirs()
        val copy = File(file.parentFile, "Pocket-$hash" + file.extension.take(12).let { if (it.isEmpty()) "" else ".$it" })
        if (!copy.exists()) backup.copyTo(copy)
        if (copy.exists()) check(copy.sha() == hash)
    }

    // Finish or roll back a provider write interrupted by process death.
    private fun recoverProviderBackups(tree: Uri, root: File, canWrite: Boolean) {
        val cr = context.contentResolver
        val snapshot = config.all
        for ((key, value) in snapshot) {
            if (!key.startsWith("pending:") || value !is String) continue
            val path = key.removePrefix("pending:")
            if (!path.startsWith("Phone/") || !validPath(path)) { config.edit().remove(key).apply(); continue }
            val parts = value.split('|')
            val backup = parts.getOrNull(0)?.let { File(backupDir(), it) }
            val original = parts.getOrNull(1).orEmpty()
            val target = parts.getOrNull(2).orEmpty()
            val file = File(root, path)
            try {
                if (!file.canonicalPath.startsWith(root.canonicalPath + File.separator)) continue
                val doc = snapshot["doc:$path"] as? String
                val uri = doc?.let { Docs.buildDocumentUriUsingTree(tree, it) }
                val remote = uri?.let { runCatching { providerHash(cr, it) }.getOrNull() }
                val hash = Regex("[0-9a-f]{64}")
                if (backup == null || !backup.isFile || !hash.matches(original) || backup.sha() != original) {
                    backup?.delete()
                    config.edit().remove(key).apply()
                    continue
                }
                if (remote == target && hash.matches(target)) {
                    // The write completed before the process stopped.
                    config.edit().putString("import:$path", target).remove(key).apply()
                    backup.delete()
                    continue
                }
                if (remote == original) {
                    config.edit().remove(key).apply()
                    backup.delete()
                    continue
                }
                if (canWrite && remote != null && uri != null) {
                    // Preserve any intervening provider edit before a recovery attempt.
                    saveProviderRevision(path,uri,remote)
                    val restored = runCatching {
                        requireNotNull(cr.openOutputStream(uri, "wt")).use { out ->
                            backup.inputStream().use { it.copyTo(out, 65536) }
                            out.flush()
                        }
                        providerHash(cr, uri) == original
                    }.getOrDefault(false)
                    if (restored) {
                        config.edit().remove(key).apply()
                        backup.delete()
                        continue
                    }
                }
                // Restoration is still impossible. Keep the original bytes as a
                // sibling and retain the pending marker so the next pass can retry
                // before either collection or write-back touches this path.
                preserveBytes(file, backup, original)
            } catch (_: Exception) {
                // Leave the pending marker for the next reconciliation pass.
            }
        }
    }

    private fun saveProviderRevision(path: String, uri: Uri, digest: String) {
        val tmp = File.createTempFile("provider-", ".part",context.cacheDir)
        try {
            requireNotNull(context.contentResolver.openInputStream(uri)).use { input ->
                tmp.outputStream().use { out ->
                    val buffer = ByteArray(65536)
                    var total = 0L
                    while (true) {
                        val n = input.read(buffer)
                        if (n == -1) break
                        total += n
                        require(total <= (2L shl 30))
                        out.write(buffer,0,n)
                    }
                }
            }
            check(tmp.sha() == digest)
            TransferHistory(context).use { it.preserve(path,tmp,digest) }
        } finally { tmp.delete() }
    }

    private fun writeBack(tree: Uri, root: File, filter: SyncPaths, checkActive: () -> Unit): Pair<Int,Int> {
        val cr = context.contentResolver
        val canWrite = cr.persistedUriPermissions.any { it.uri == tree && it.isWritePermission }
        var written = 0
        var conflicts = 0
        if (!canWrite) return 0 to 0
        val snapshot = config.all
        val mime = android.webkit.MimeTypeMap.getSingleton()
        // New files created in the managed Phone tree by the desktop or a peer.
        for (file in root.walkTopDown().filter { it.isFile }.take(8192)) {
            val path = file.relativeTo(root).invariantSeparatorsPath
            checkActive()
            if (!path.startsWith("Phone/") || !validPath(path) || !filter.includes(path)) continue
            if (file.name.startsWith("Pocket-") || file.name.startsWith(".")) continue
            if (snapshot.containsKey("import:$path") || snapshot.containsKey("pending:$path")) continue
            val local = file.sha()
            runCatching {
                val parts = path.split('/').drop(1)
                val parent = ensureFolder(tree, parts.dropLast(1)) ?: error("Phone folder unavailable")
                val name = parts.last()
                if (findChild(tree, parent, name, false) != null) {
                    preserve(file, local)
                    conflicts++
                    return@runCatching
                }
                val ext = name.substringAfterLast('.', "").lowercase()
                val type = mime.getMimeTypeFromExtension(ext) ?: "application/octet-stream"
                val uri = Docs.createDocument(cr, Docs.buildDocumentUriUsingTree(tree, parent), type, name)
                    ?: error("Provider refused new file")
                val doc = Docs.getDocumentId(uri) ?: error("Missing document id")
                requireNotNull(cr.openOutputStream(uri, "wt")).use { out ->
                    file.inputStream().use { input -> input.copyTo(out, 65536) }
                    out.flush()
                }
                val actual = providerHash(cr,uri)
                if (actual != local) {
                    saveProviderRevision(path,uri,actual)
                    runCatching { Docs.deleteDocument(cr, uri) }
                    error("Provider write verification failed")
                }
                val after = runCatching {
                    cr.query(uri, arrayOf("last_modified"), null, null, null)?.use { c ->
                        if (c.moveToFirst()) c.getString(0) else null
                    }
                }.getOrNull()
                config.edit().putString("import:$path", local)
                    .putString("doc:$path", doc)
                    .putString("stamp:$path", after ?: "0")
                    .putString("source:$path", "$tree/$doc/${after ?: "0"}/${file.length()}").apply()
                written++
            }.onFailure { conflicts++ }
        }
        for ((key, value) in snapshot) {
            if (!key.startsWith("import:") || value !is String) continue
            val path = key.removePrefix("import:")
            checkActive()
            if (!path.startsWith("Phone/") || !validPath(path) || !filter.includes(path)) continue
            val file = File(root, path)
            if (!file.isFile || !file.canonicalPath.startsWith(root.canonicalPath + File.separator)) continue
            // Leave an unresolved interrupted write for recoverProviderBackups.
            if (snapshot.containsKey("pending:$path")) continue
            val local = file.sha()
            if (local == value) continue
            val doc = snapshot["doc:$path"] as? String ?: continue
            val stamp = snapshot["stamp:$path"] as? String
            runCatching {
                val uri = Docs.buildDocumentUriUsingTree(tree, doc)
                val safeDoc = doc.map { if (it.isLetterOrDigit() || it == '-' || it == '_') it else '_' }
                    .joinToString("").take(32)
                val backup = File.createTempFile("write-$safeDoc-", ".bak", backupDir())
                val remote = MessageDigest.getInstance("SHA-256")
                requireNotNull(cr.openInputStream(uri)).use { input ->
                    FileOutputStream(backup).use { saved ->
                        val buf = ByteArray(65536)
                        var total = 0L
                        while (true) {
                            val n = input.read(buf)
                            if (n < 0) break
                            total += n
                            require(total <= (2L shl 30))
                            remote.update(buf, 0, n)
                            saved.write(buf, 0, n)
                        }
                        saved.flush()
                        saved.fd.sync()
                    }
                }
                if (remote.digest().hex() != value) {
                    backup.delete()
                    preserve(file, local)
                    config.edit().remove("source:$path").remove("pending:$path").apply()
                    conflicts++
                    return@runCatching
                }
                // Record the durable backup before truncating the provider file.
                TransferHistory(context).use { it.preserve(path,backup,value) }
                check(config.edit().putString("pending:$path", "${backup.name}|$value|$local").commit())
                requireNotNull(cr.openOutputStream(uri, "wt")).use { out ->
                    file.inputStream().use { input -> input.copyTo(out, 65536) }
                    out.flush()
                }
                val actual = providerHash(cr,uri)
                if (actual != local) {
                    saveProviderRevision(path,uri,actual)
                    val restored = runCatching {
                        requireNotNull(cr.openOutputStream(uri, "wt")).use { out ->
                            backup.inputStream().use { it.copyTo(out, 65536) }
                            out.flush()
                        }
                        providerHash(cr, uri) == value
                    }.getOrDefault(false)
                    if (restored) {
                        config.edit().remove("pending:$path").apply()
                        backup.delete()
                    }
                    error("Provider write verification failed")
                }
                val after = runCatching {
                    cr.query(uri, arrayOf("last_modified"), null, null, null)?.use { c ->
                        if (c.moveToFirst()) c.getString(0) else null
                    }
                }.getOrNull() ?: stamp
                val edit = config.edit().putString("import:$path", local).remove("pending:$path")
                if (after != null) edit.putString("stamp:$path", after)
                check(edit.putString("source:$path", "$tree/$doc/${after ?: "0"}/${file.length()}").commit())
                backup.delete()
                written++
            }.onFailure { conflicts++ }
        }
        return written to conflicts
    }

    private fun preserve(file: File, hash: String) {
        val copy = File(file.parentFile,"Pocket-$hash"+file.extension.take(12).let { if (it.isEmpty()) "" else ".$it" })
        if (!copy.exists()) {
            val temp = File.createTempFile(".conflict-",null,file.parentFile)
            try {
                file.inputStream().use { input -> temp.outputStream().use { input.copyTo(it); it.fd.sync() } }
                check(temp.sha()==hash && temp.renameTo(copy))
            } finally { temp.delete() }
        }
        check(copy.sha()==hash)
    }

    private fun reading(channel: Channel, request: JSONObject, file: File, hash: String) {
        val uri = Uri.fromFile(file)
        val pageKey = "reader.page.$uri"
        val prefix = "paired.$hash."
        val ink = JSONObject()
        val snapshot = prefs.all
        for ((key,value) in snapshot) if (key.startsWith(prefix) && value is String)
            ink.put(key.removePrefix(prefix),JSONArray(value))
        // On first association migrate annotations saved before pairing into the
        // paired layer so local ink is uploaded and survives the identity change.
        if (snapshot["identity.$uri"] == null) {
            val previewPrefix = "preview.$uri."
            for ((key,value) in snapshot) {
                if (!key.startsWith(previewPrefix) || value !is String || !value.startsWith("marks.")) continue
                val pageIndex = key.removePrefix(previewPrefix).toIntOrNull()?.takeIf { it in 0 until 100000 } ?: continue
                val n = (pageIndex + 1).toString()
                if (ink.has(n)) continue
                val saved = snapshot[value] as? String ?: continue
                val rows = runCatching { JSONArray(saved) }.getOrNull() ?: continue
                if (rows.length() <= 1024) ink.put(n, rows)
            }
        }
        val prior = JSONObject(config.getString("ink:$hash","{}") ?: "{}")
        val page = if (snapshot["identity.$uri"]==hash) prefs.getInt(pageKey,-1)+1 else 0
        channel.send(request.put("op","read").put("page",page).put("previous",config.getInt("page:$hash",0)).put("ink",ink).put("prior",prior))
        val result = JSONObject(channel.line())
        val next = result.getInt("page")
        val edit = prefs.edit().putString("identity.$uri",hash)
        if (prefs.all[pageKey]==snapshot[pageKey]) {
            if (next in 1..100000) edit.putInt(pageKey,next-1)
            else if (snapshot["identity.$uri"]!=hash) edit.remove(pageKey)
        }
        val layers = result.getJSONObject("ink")
        for (n in prior.keys()) {
            if (!layers.has(n) && prefs.all[prefix+n]==snapshot[prefix+n]) edit.remove(prefix+n)
        }
        for (n in layers.keys()) {
            require(n.toInt() in 1..100000)
            val marks = layers.getJSONArray(n)
            validateMarks(marks, 250000)
            if (prefs.all[prefix+n]==snapshot[prefix+n]) edit.putString(prefix+n,marks.toString())
        }
        val objects = result.optJSONObject("objects") ?: JSONObject()
        val objectPrefix = "objects.$prefix"
        for ((key,value) in snapshot) if (key.startsWith(objectPrefix) && value is String) {
            val n = key.removePrefix(objectPrefix)
            if (!objects.has(n) && prefs.all[key]==snapshot[key]) edit.remove(key)
        }
        for (n in objects.keys()) {
            require(n.toInt() in 1..100000)
            val rows = objects.getJSONArray(n)
            validateObjects(rows)
            val key = objectPrefix+n
            if (prefs.all[key]==snapshot[key]) edit.putString(key,rows.toString())
        }
        check(edit.commit())
        config.edit().putInt("page:$hash",next).putString("ink:$hash",layers.toString()).apply()
    }

    fun run(progress: (Int, Int) -> Unit = { _, _ -> }, active: () -> Boolean = { true }): String = synchronized(lock) {
        val session = code
        if (session.isEmpty()) return "No paired library"
        try {
            val filter = SyncPaths(paths)
            val onlyUnmetered = unmetered
            var checkedAt = android.os.SystemClock.elapsedRealtime()
            fun checkActive() {
                if (!active()) throw CancellationException("Sync cancelled. Partial transfers can resume.")
                if (onlyUnmetered && android.os.SystemClock.elapsedRealtime() - checkedAt >= 1000L) {
                    check(!network.isActiveNetworkMetered) { "Paused for an unmetered network" }
                    checkedAt = android.os.SystemClock.elapsedRealtime()
                }
            }
            checkActive()
            if (unmetered && network.isActiveNetworkMetered) {
                val waiting = "Queued for an unmetered network"
                config.edit().putString("status", waiting).apply()
                return waiting
            }
            val (client,invitation)=vault.read()
            val (_,host,pin,token,relay) = invitation.split('|')
            check(pin==session)
            val relays = relay.split(',').map(String::trim).filter(String::isNotEmpty)
            val root = library.apply { mkdirs() }
            val treeUri = config.getString("tree", null)?.let { Uri.parse(it) }
            val treeError = runCatching {
                treeUri?.let { tree ->
                    val canWrite = context.contentResolver.persistedUriPermissions.any {
                        it.uri == tree && it.isWritePermission
                    }
                    // Recover an interrupted provider write before collecting or syncing
                    // so a partially written provider file never reaches the desktop.
                    recoverProviderBackups(tree, root, canWrite)
                    collect(tree, root, filter, ::checkActive)
                }
            }.onFailure { if (it is CancellationException) throw it }.isFailure
            checkActive()
            val addresses = sequence { yield(host); yield(discover(pin)); yieldAll(relays) }.filterNotNull().filter { it.isNotBlank() }.distinct()
            val (address,socket) = addresses.mapNotNull { addr -> runCatching { addr to connect(addr,pin) }.getOrNull() }
                .firstOrNull() ?: error("Offline · check Wi-Fi and retry")
            socket.use {
                check(code==session)
                checkActive()
                val peer = Channel(socket, ::checkActive)
                peer.send(JSONObject().put("token",token).put("client",client)
                    .put("paths", JSONArray(paths.lines().filter(String::isNotEmpty))))
                val remote = JSONObject(peer.line())
                val names = remote.keys().asSequence().filter(filter::includes).toMutableSet()
                root.walkTopDown().filter { it.isFile }.map { it.relativeTo(root).invariantSeparatorsPath }.filter(::validPath).filter(filter::includes).forEach { names.add(it) }
                require(names.size<=8192)
                var changed = 0
                TransferHistory(context).use { history ->
                    for ((index, name) in names.withIndex()) {
                        progress(index + 1, names.size)
                        checkActive()
                        check(code==session && validPath(name))
                        val file = File(root,name)
                        val local = if (file.exists()) file.sha() else ""
                        val other = remote.optString(name,"")
                        require(other.isEmpty() || other.matches(Regex("[0-9a-f]{64}")))
                        val base = config.getString("base:$name",null)
                        val request = JSONObject().put("name",name).put("base",other)
                        val hash = when {
                            local==other -> local
                            other.isEmpty() || (base==other && local.isNotEmpty()) -> {
                                peer.upload(request,file,local)
                                history.record("Sent",name,file.length(),local)
                                changed++
                                local
                            }
                            else -> {
                                if (local.isNotEmpty()) {
                                    history.preserve(name,file,local)
                                    if (local!=base) preserve(file,local)
                                }
                                peer.download(request,file,other,local)
                                history.record("Received",name,file.length(),other)
                                changed++
                                other
                            }
                        }
                        config.edit().putString("base:$name",hash).apply()
                        if (file.extension.lowercase() in setOf("pdf","pptx"))
                            reading(peer,request.put("base",hash),file,hash)
                    }
                }
                var writeFailed = false
                val (written, conflicts) = if (treeError) 0 to 0 else runCatching {
                    treeUri?.let { writeBack(it, root, filter, ::checkActive) } ?: (0 to 0)
                }.onFailure { writeFailed = true }.getOrDefault(0 to 0)
                checkActive()
                peer.send(JSONObject().put("op","done"))
                check(peer.line()=="true")
                val route = when {
                    relays.contains(address) -> "Tunnel"
                    address == host -> "Direct"
                    else -> "Nearby"
                }
                "$route · $changed transferred · ${names.size} files" +
                    (if (written > 0) " · $written saved to phone folder" else "") +
                    (if (conflicts > 0) " · $conflicts kept as copies" else "") +
                    (if (treeError || writeFailed) " · Check phone folder grant or free space" else "")
            }.also { config.edit().putString("status",it).apply() }
        } catch (e: Exception) {
            config.edit().putString("status",e.message?.take(96) ?: "Disconnected · retry scheduled").apply()
            throw e
        }
    }
    companion object { private val lock = Any() }
}

class WirelessJob: JobService() {
    private var job: Job? = null
    override fun onStartJob(params: JobParameters): Boolean {
        job = CoroutineScope(Dispatchers.IO).launch {
            val retry = runCatching { Wireless(applicationContext).run { isActive } }.isFailure
            if (isActive) jobFinished(params,retry)
        }
        return true
    }
    override fun onStopJob(params: JobParameters): Boolean {
        job?.cancel()
        return true
    }
}
