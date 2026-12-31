package io.prism.pocket

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.provider.MediaStore
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File

internal data class SearchHit(
    val title: String,
    val detail: String,
    val kind: String,
    val reference: String,
    val page: Int = 0,
    val uri: Uri? = null,
    val score: Int = 0
)

internal object UniversalSearch {
    private const val MAX_TEXT = 262_144

    fun search(context: Context, rawQuery: String): List<SearchHit> {
        val query = rawQuery.trim().lowercase()
        if (query.length < 2) return emptyList()
        val hits = ArrayList<SearchHit>()
        // Notes
        val prefs = context.getSharedPreferences("local", 0)
        val ids = prefs.getString("notebook.ids", "note").orEmpty().split(',')
        for (key in ids) {
            val body = prefs.getString(key, "").orEmpty()
            if (body.lowercase().contains(query)) {
                hits.add(SearchHit(body.lineSequence().firstOrNull()?.take(80) ?: "Note", "Note · local",
                    "note", key, score = 90))
            }
        }
        // Scan sessions: titles, tags and offline OCR text.
        val scans = ScanStore(context).listSessions()
        for (s in scans) {
            val ocr = s.pages.mapNotNull { it.ocr?.text }.joinToString("\n")
            val haystack = (s.title + "\n" + s.tags.joinToString(" ") + "\n" + ocr).lowercase()
            if (haystack.contains(query)) {
                val snippet = ocr.lineSequence().firstOrNull {
                    it.lowercase().contains(query)
                }?.take(100) ?: "Scan · ${s.pages.size} pages"
                hits.add(SearchHit(s.title, snippet, "scan", s.id, score = 100))
            }
        }
        // Spaces cards
        val spaces = SpacesStore(context).boards()
        for (b in spaces) for (c in b.cards) {
            val body = (c.title + "\n" + c.subtitle + "\n" + c.reference).lowercase()
            if (body.contains(query)) {
                hits.add(SearchHit(c.title, "${b.name} · ${c.kind.name.lowercase()}", "space", c.id,
                    page = c.page, score = 70))
            }
        }
        // Local files, Incoming, paired library, scan exports, cache exports.
        val roots = ArrayList<Pair<String, File>>()
        roots.add("Incoming" to File(context.filesDir, "Incoming"))
        roots.add("Scans" to File(context.filesDir, "scans"))
        roots.add("Exports" to File(context.filesDir, "exports"))
        val wireless = Wireless(context)
        if (wireless.code.isNotEmpty()) roots.add("Paired library" to wireless.library)
        for ((label, root) in roots) {
            if (!root.exists()) continue
            root.walkTopDown().maxDepth(6).filter { it.isFile && !it.name.startsWith(".") }
                .take(4000).forEach { file ->
                    val name = file.name
                    var score = -1
                    var detail = "$label · ${formatBytes(file.length())}"
                    if (name.lowercase().contains(query)) score = 80
                    else {
                        val ext = name.substringAfterLast('.', "").lowercase()
                        if (ext in setOf("txt", "md", "csv", "json", "xml", "log", "kt", "rs", "py", "js")) {
                            val text = runCatching {
                                file.inputStream().use { input ->
                                    val buf = ByteArray(MAX_TEXT)
                                    val n = input.read(buf)
                                    if (n <= 0) "" else String(buf, 0, n, Charsets.UTF_8)
                                }
                            }.getOrDefault("")
                            if (text.lowercase().contains(query)) {
                                score = 60
                                detail = "$label · text match"
                            }
                        } else if (ext in setOf("pdf", "prismread") && file.length() < (4 shl 20)) {
                            // Scan sessions already search OCR; avoid decoding arbitrary PDFs here.
                            if (label == "Scans" && name.startsWith("export-")) {
                                val sessionId = file.parentFile?.name
                                val session = sessionId?.let { scans.firstOrNull { s -> s.id == it } }
                                if (session?.pages?.any { it.ocr?.text?.lowercase()?.contains(query) == true } == true) {
                                    score = 75; detail = "Scan PDF · OCR match"
                                }
                            }
                        }
                    }
                    if (score >= 0) hits.add(SearchHit(name, detail, "file", file.absolutePath,
                        uri = Uri.fromFile(file), score = score))
                }
        }
        // MediaStore documents for PDFs and office files saved by other apps / PRISM.
        runCatching {
            val projection = arrayOf(MediaStore.Files.FileColumns._ID, MediaStore.Files.FileColumns.DISPLAY_NAME,
                MediaStore.Files.FileColumns.MIME_TYPE, MediaStore.Files.FileColumns.SIZE)
            context.contentResolver.query(MediaStore.Files.getContentUri("external"), projection,
                "${MediaStore.Files.FileColumns.DISPLAY_NAME} LIKE ?", arrayOf("%$rawQuery%"),
                "${MediaStore.Files.FileColumns.DATE_MODIFIED} DESC")?.use { c ->
                var count = 0
                while (c.moveToNext() && count < 40) {
                    val id = c.getLong(0)
                    val name = c.getString(1) ?: continue
                    val ext = name.substringAfterLast('.', "").lowercase()
                    if (ext !in setOf("pdf", "docx", "xlsx", "pptx", "csv", "txt", "md", "jpg", "png", "jpeg")) continue
                    val uri = android.content.ContentUris.withAppendedId(
                        MediaStore.Files.getContentUri("external"), id)
                    hits.add(SearchHit(name, "On device · ${formatBytes(c.getLong(3))}", "file",
                        uri.toString(), uri = uri, score = 50))
                    count++
                }
            }
        }
        return hits.distinctBy { it.kind to it.reference }.sortedByDescending { it.score }.take(120)
    }
}

@Composable
internal fun UniversalSearchScreen(onNote: (String) -> Unit, onCard: (String) -> Unit,
                                   onBack: () -> Unit, onOpenUri: (Uri, Int) -> Unit,
                                   onOpenScan: (String) -> Unit) {
    val context = LocalContext.current
    var query by remember { mutableStateOf("") }
    var hits by remember { mutableStateOf(emptyList<SearchHit>()) }
    var searching by remember { mutableStateOf(false) }
    val scope = rememberCoroutineScope()
    var message by remember { mutableStateOf("") }
    BackHandler { onBack() }
    LaunchedEffect(query) {
        if (query.trim().length < 2) { searching = false; hits = emptyList(); return@LaunchedEffect }
        searching = true
        hits = withContext(Dispatchers.IO) { UniversalSearch.search(context, query) }
        searching = false
    }
    ToolScreen("Search", "Files, notes, scans OCR and Spaces", onBack) {
        MessageBanner(message) { message = "" }
        OutlinedTextField(query, { query = it.take(120) }, Modifier.fillMaxWidth().padding(12.dp),
            label = { Text("Search everything offline") }, singleLine = true)
        if (searching) LinearProgressIndicator(Modifier.fillMaxWidth())
        if (query.trim().length >= 2 && !searching && hits.isEmpty()) {
            EmptyState("No matches", "Try a filename, note text, scan OCR word or Spaces card title.")
        }
        Column(Modifier.fillMaxWidth().weight(1f).verticalScroll(rememberScrollState()).padding(horizontal = 12.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp)) {
            for (hit in hits) {
                GlassCard(Modifier.fillMaxWidth(), onClick = {
                    when (hit.kind) {
                        "scan" -> onOpenScan(hit.reference)
                        "note" -> onNote(hit.reference)
                        "space" -> onCard(hit.reference)
                        else -> hit.uri?.let { onOpenUri(it, hit.page) }
                    }
                }, padding = 12) {
                    Text(hit.title, fontWeight = FontWeight.SemiBold, maxLines = 2, overflow = TextOverflow.Ellipsis)
                    Text(hit.detail, style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant, maxLines = 2, overflow = TextOverflow.Ellipsis)
                }
            }
            Spacer(Modifier.height(24.dp))
        }
    }
}

@Composable
internal fun FileManagerScreen(onScan: (String) -> Unit, onCard: (String) -> Unit,
                               onBack: () -> Unit, onOpenUri: (Uri, Int) -> Unit,
                               onSearch: () -> Unit) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val wireless = remember { Wireless(context) }
    var location by remember { mutableStateOf("Home") }
    var revision by remember { mutableIntStateOf(0) }
    var message by remember { mutableStateOf("") }
    var query by remember { mutableStateOf("") }
    var busy by remember { mutableStateOf(false) }
    fun operate(action: () -> String) {
        if (busy) return
        busy = true
        scope.launch {
            try { message = withContext(Dispatchers.IO) { action() } }
            catch (e: Exception) { message = e.message?.take(140) ?: "File operation failed" }
            finally { revision++; busy = false }
        }
    }
    val picker = androidx.activity.compose.rememberLauncherForActivityResult(
        androidx.activity.result.contract.ActivityResultContracts.OpenMultipleDocuments()
    ) { uris ->
        if (uris.isNotEmpty()) {
            location = "Incoming"
            query = ""
            operate {
                val count = uris.count { runCatching { LocalFiles.import(context, it) }.isSuccess }
                "Imported $count of ${uris.size} files"
            }
        }
    }
    data class Entry(val name: String, val detail: String, val uri: Uri, val file: File?, val target: String? = null)
    val entries = remember(location, revision, wireless.code, query) {
        val out = ArrayList<Entry>()
        fun addTree(label: String, root: File) {
            if (!root.exists()) return
            val files = root.walkTopDown().maxDepth(4).filter { it.isFile && !it.name.startsWith(".") }
                .sortedByDescending { it.lastModified() }.take(400)
            for (f in files) {
                if (query.isNotBlank() && !f.name.contains(query, true) &&
                    !f.relativeTo(root).path.contains(query, true)) continue
                out.add(Entry(f.relativeTo(root).path.ifBlank { f.name },
                    "$label · ${formatBytes(f.length())}", Uri.fromFile(f), f))
            }
        }
        when (location) {
            "Incoming" -> addTree("Incoming", File(context.filesDir, "Incoming"))
            "Paired library" -> if (wireless.code.isNotEmpty()) addTree("Paired", wireless.library)
            "Exports" -> addTree("Exports", File(context.filesDir, "exports"))
            "Trash" -> addTree("Trash", File(context.filesDir, "Trash"))
            "Scans" -> for (scan in ScanStore(context).listSessions()) {
                if (scan.title.contains(query, true))
                    out.add(Entry(scan.title, "${scan.pages.size} pages", Uri.EMPTY, null, scan.id))
            }
            "Spaces" -> {
                for (b in SpacesStore(context).boards()) for (c in b.cards) {
                    if (query.isNotBlank() && !c.title.contains(query, true)) continue
                    val uri = when (c.kind) {
                        SpaceCardKind.FILE, SpaceCardKind.IMAGE -> runCatching { Uri.parse(c.reference) }.getOrNull()
                        else -> null
                    }
                    out.add(Entry(c.title, "${b.name} · ${c.kind.name.lowercase()}", uri ?: Uri.EMPTY,
                        null, c.id))
                }
            }
            else -> addTree("Incoming", File(context.filesDir, "Incoming"))
        }
        out
    }
    BackHandler { onBack() }
    ToolScreen("Files", "Offline library, imports and provider sync", onBack, actions = {
        TextButton(enabled = !busy, onClick = { picker.launch(arrayOf("*/*")) }) { Text("Import") }
        TextButton(onClick = onSearch) { Text("Search") }
    }) {
        MessageBanner(message) { message = "" }
        ChipRow {
            for (loc in listOf("Home", "Incoming", "Paired library", "Scans", "Spaces", "Exports", "Trash")) {
                SmallChip(loc, loc == location) { location = loc }
            }
        }
        OutlinedTextField(query, { query = it.take(100) }, Modifier.fillMaxWidth().padding(12.dp),
            label = { Text("Filter this location") }, singleLine = true)
        if (location == "Home") {
            GlassCard(Modifier.fillMaxWidth().padding(horizontal = 12.dp), padding = 12) {
                Text("Incoming", fontWeight = FontWeight.SemiBold)
                Text("${File(context.filesDir, "Incoming").listFiles()?.count { it.isFile } ?: 0} files received from nearby devices",
                    style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                Spacer(Modifier.height(6.dp))
                Text("Paired desktop", fontWeight = FontWeight.SemiBold)
                Text(if (wireless.code.isEmpty()) "Not paired · open Connect to pair"
                    else "${wireless.files().size} synced files · ${wireless.status}",
                    style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                Spacer(Modifier.height(6.dp))
                Text("Storage roots are app-scoped. Provider folders stay in place; choose files with the system picker.",
                    style = MaterialTheme.typography.bodySmall)
            }
        }
        Column(Modifier.fillMaxWidth().weight(1f).verticalScroll(rememberScrollState()).padding(horizontal = 12.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp)) {
            if (entries.isEmpty()) EmptyState("Nothing here yet", "Receive files, sync a desktop library, scan documents or add a Spaces card.")
            for (entry in entries) {
                GlassCard(Modifier.fillMaxWidth(), padding = 10, onClick = {
                    when {
                        entry.target == null -> onOpenUri(entry.uri, 0)
                        location == "Scans" -> onScan(entry.target)
                        else -> onCard(entry.target)
                    }
                }) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Column(Modifier.weight(1f)) {
                            Text(entry.name, fontWeight = FontWeight.Medium, maxLines = 2, overflow = TextOverflow.Ellipsis)
                            Text(entry.detail, style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant)
                        }
                        if (entry.uri != Uri.EMPTY) TextButton(enabled = !busy, onClick = {
                            scope.launch {
                                try {
                                    val uri = withContext(Dispatchers.IO) {
                                        val file = entry.file ?: return@withContext entry.uri
                                        val dir = File(context.cacheDir, "share/${java.util.UUID.randomUUID()}")
                                        val copy = file.inputStream().use { LocalFiles.copy(dir, file.name, it) }
                                        androidx.core.content.FileProvider.getUriForFile(context, context.packageName + ".files", copy)
                                    }
                                    require(uri.scheme == "content")
                                    launchShare(context, uri, mimeForName(entry.name))
                                } catch (_: Exception) { message = "This file is unavailable for sharing" }
                            }
                        }) { Text("Share") }
                    }
                    val local = entry.file
                    if (local != null) ChipRow {
                        if (location != "Trash") {
                            TextButton(enabled = !busy, onClick = { operate {
                                val copy = local.inputStream().use { LocalFiles.copy(File(context.filesDir, "Incoming"), local.name, it) }
                                "Copied to Incoming · ${copy.name}"
                            } }) { Text("Duplicate") }
                            if (wireless.code.isNotEmpty() && location != "Paired library")
                                TextButton(enabled = !busy, onClick = { operate {
                                    val queued = wireless.queueCopy(local)
                                    "Queued ${queued.name} · ${wireless.run()}"
                                } }) { Text("Sync copy") }
                        }
                        if (location != "Paired library") {
                            val restore = location == "Trash"
                            TextButton(enabled = !busy, onClick = { operate {
                                val moved = LocalFiles.trash(context, local, restore)
                                if (restore) "Restored ${moved.name}" else "Moved to Trash"
                            } }) { Text(if (restore) "Restore" else "Trash") }
                        }
                    }
                }
            }
            Spacer(Modifier.height(24.dp))
        }
    }
}
