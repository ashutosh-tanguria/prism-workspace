package io.prism.pocket

import android.content.ContentValues
import android.content.Context
import android.database.sqlite.SQLiteDatabase
import android.database.sqlite.SQLiteOpenHelper
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import java.io.File
import java.text.DateFormat
import java.util.Date
import kotlinx.coroutines.*

internal data class TransferEntry(val id: Long, val time: Long, val action: String,
                                  val name: String, val size: Long, val hash: String)

internal class TransferHistory(private val context: Context) :
    SQLiteOpenHelper(context,"transfer-history.sqlite",null,1) {
    override fun onCreate(db: SQLiteDatabase) {
        db.execSQL("""CREATE TABLE events(
            id INTEGER PRIMARY KEY, time INTEGER NOT NULL, action TEXT NOT NULL,
            name TEXT NOT NULL, size INTEGER NOT NULL, hash TEXT NOT NULL)""")
    }
    override fun onUpgrade(db: SQLiteDatabase, oldVersion: Int, newVersion: Int) =
        error("Unknown history version")

    fun record(action: String, name: String, size: Long, hash: String) {
        writableDatabase.insertOrThrow("events", null, ContentValues().apply {
            put("time",System.currentTimeMillis())
            put("action",action)
            put("name",name)
            put("size",size)
            put("hash",hash)
        })
        writableDatabase.execSQL("""DELETE FROM events WHERE action != 'Revision' AND id <=
            (SELECT id FROM events WHERE action != 'Revision' ORDER BY id DESC LIMIT 1 OFFSET 4096)""")
    }

    private fun revision(hash: String): File {
        require(hash.matches(Regex("[a-f0-9]{64}")))
        return File(context.filesDir,"revisions/$hash")
    }

    /** Only one blob per distinct old content, shared by all paths. */
    fun preserve(name: String, file: File, hash: String) {
        val blob = revision(hash)
        if (!blob.exists()) {
            val parent = requireNotNull(blob.parentFile)
            parent.mkdirs()
            val pending = File.createTempFile(".revision-",null,parent)
            try {
                file.inputStream().use { input ->
                    pending.outputStream().use { input.copyTo(it); it.fd.sync() }
                }
                check(pending.sha256Hex() == hash) { "Local file changed while saving history" }
                check(pending.renameTo(blob))
            } finally { pending.delete() }
        }
        check(blob.sha256Hex() == hash) { "Previous revision failed its integrity check" }
        record("Revision",name,blob.length(),hash)
    }

    fun restore(entry: TransferEntry): File {
        val blob = revision(entry.hash)
        check(blob.sha256Hex() == entry.hash) { "Revision no longer matches its saved digest" }
        return blob.inputStream().use {
            LocalFiles.copy(File(context.filesDir,"Incoming"),"Recovered-"+File(entry.name).name,it)
        }
    }

    fun recent(before: Long, versions: Boolean): List<TransferEntry> {
        val clause = if (versions) "AND action='Revision'" else ""
        return readableDatabase.rawQuery(
            "SELECT id,time,action,name,size,hash FROM events WHERE id < ? $clause ORDER BY id DESC LIMIT 100",
            arrayOf(before.toString())
        ).use { cursor ->
            buildList {
                while (cursor.moveToNext()) add(TransferEntry(cursor.getLong(0),cursor.getLong(1),
                    cursor.getString(2),cursor.getString(3),cursor.getLong(4),cursor.getString(5)))
            }
        }
    }
}

@Composable
internal fun TransferHistoryScreen(onBack: () -> Unit, onOpen: (File) -> Unit) {
    val context = LocalContext.current.applicationContext
    val scope = rememberCoroutineScope()
    var rows by remember { mutableStateOf(emptyList<TransferEntry>()) }
    var versions by remember { mutableStateOf(false) }
    var before by remember { mutableLongStateOf(Long.MAX_VALUE) }
    var message by remember { mutableStateOf("") }
    var restoring by remember { mutableStateOf(false) }
    val date = remember { DateFormat.getDateTimeInstance(DateFormat.SHORT, DateFormat.SHORT) }
    LaunchedEffect(before, versions) {
        try {
            val next = withContext(Dispatchers.IO) { TransferHistory(context).use { it.recent(before,versions) } }
            rows = if (before == Long.MAX_VALUE) next else rows + next
            if (next.isEmpty()) message = "No older entries"
        } catch (e: Exception) { message = "Cannot read transfer history" }
    }
    BackHandler { onBack() }
    ToolScreen("Transfer history","Paired libraries on this device",onBack) {
        MessageBanner(message) { message = "" }
        ChipRow {
            for (only in listOf(false,true)) SmallChip(if (only) "Previous versions" else "All",only == versions) {
                if (versions != only) { before = Long.MAX_VALUE; versions = only; rows = emptyList(); message = "" }
            }
        }
        LazyColumn(Modifier.weight(1f).padding(12.dp),verticalArrangement = Arrangement.spacedBy(8.dp)) {
            items(rows,key = { it.id }) { row ->
                GlassCard(Modifier.fillMaxWidth()) {
                    Text(row.name)
                    Text("${row.action} · ${formatBytes(row.size)} · ${date.format(Date(row.time))}",
                        style = MaterialTheme.typography.bodySmall)
                    if (row.action == "Revision") TextButton(enabled = !restoring,onClick = {
                        restoring = true
                        scope.launch {
                            try {
                                val copy = withContext(Dispatchers.IO) { TransferHistory(context).use { it.restore(row) } }
                                onOpen(copy)
                            } catch (e: Exception) { message = e.message ?: "Could not restore copy" }
                            finally { restoring = false }
                        }
                    }) { Text("Restore to Incoming and open") }
                }
            }
            if (rows.size >= 100 && rows.size % 100 == 0 && rows.last().id != before)
                item { TextButton(onClick = { before = rows.last().id }) { Text("Older transfers") } }
        }
    }
}
