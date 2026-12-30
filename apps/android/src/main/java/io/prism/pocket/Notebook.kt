package io.prism.pocket

import android.content.SharedPreferences
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts.CreateDocument
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.*
import java.util.UUID

// Keep the original single-note key live across upgrades and downgrades.
@Composable
fun Notebook(prefs: SharedPreferences) {
    val resolver = LocalContext.current.contentResolver
    val scope = rememberCoroutineScope()
    var ids by remember { mutableStateOf(prefs.getString("notebook.ids", "note")!!.split(",")) }
    var id by remember { mutableStateOf(prefs.getString("notebook.active", "note")!!.takeIf { it in ids } ?: "note") }
    var query by remember { mutableStateOf("") }
    var archived by remember { mutableStateOf(false) }
    var message by remember { mutableStateOf("") }
    var revision by remember { mutableIntStateOf(0) }
    fun select(key: String) {
        id = key
        prefs.edit().putString("notebook.active", key).apply()
    }
    fun read(key: String) = prefs.getString(key, "").orEmpty()
    fun title(key: String) = read(key).take(64).substringBefore('\n').ifBlank { "Untitled" }
    val export = rememberLauncherForActivityResult(CreateDocument("text/plain")) { uri ->
        val snapshot = prefs.getString("notebook.export", null)
        prefs.edit().remove("notebook.export").apply()
        if (uri != null && snapshot != null) scope.launch {
            message = try {
                withContext(Dispatchers.IO) {
                    requireNotNull(resolver.openOutputStream(uri, "wt")).bufferedWriter().use { it.write(snapshot) }
                }
                "Text copy saved"
            } catch (e: CancellationException) { throw e }
              catch (_: Exception) { "Could not save a copy. Choose a writable folder." }
        }
    }
    val visible = remember(ids, query, archived, revision) {
        ids.filter { prefs.getBoolean("archive.$it", false) == archived &&
            (query.isBlank() || read(it).contains(query, ignoreCase = true)) }
    }
    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
        TextButton(onClick = { archived = !archived; query = "" }) {
            Text(if (archived) "Back to notes" else "Archive")
        }
        Button(enabled = ids.size < 100, onClick = {
            val key = "note." + UUID.randomUUID()
            ids = listOf(key) + ids
            prefs.edit().putString("notebook.ids", ids.joinToString(",")).apply()
            archived = false
            query = ""
            select(key)
        }) { Text("New note") }
    }
    OutlinedTextField(query, { query = it }, Modifier.fillMaxWidth(), singleLine = true,
        label = { Text(if (archived) "Search archived notes" else "Search notes") })
    Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        for (key in visible) key(key) {
            FilterChip(selected = key == id, onClick = { select(key); query = "" },
                label = { Text(title(key), Modifier.widthIn(max = 160.dp), maxLines = 1, overflow = TextOverflow.Ellipsis) })
        }
    }
    if (visible.isEmpty()) Text(if (query.isBlank()) "No notes here" else "No matching notes")
    if (id in visible && query.isBlank()) key(id) {
        var body by remember { mutableStateOf(read(id)) }
        OutlinedTextField(body, {
            if (it.length <= 65536 || it.length < body.length) {
                body = it
                prefs.edit().putString(id, it).apply()
                revision++
                message = ""
            } else message = "Note limit reached. Start a new note."
        }, Modifier.fillMaxWidth(), minLines = 6, maxLines = 16, readOnly = archived,
            label = { Text(if (archived) "Archived note" else "First line becomes the title") })
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            OutlinedButton(onClick = {
                prefs.edit().putBoolean("archive.$id", !archived).apply()
                revision++
                val next = visible.firstOrNull { it != id }
                if (next != null) select(next) else archived = !archived
            }) { Text(if (archived) "Restore" else "Archive note") }
            TextButton(onClick = {
                prefs.edit().putString("notebook.export", body).apply()
                export.launch("Prism-note.txt")
            }) { Text("Export text") }
        }
        Text("Saved on this device · ${body.length} characters", style = MaterialTheme.typography.bodySmall)
    }
    if (message.isNotEmpty()) Text(message)
}
