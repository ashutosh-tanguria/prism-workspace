package io.prism.pocket

import android.net.Uri
import android.widget.MediaController
import android.widget.VideoView
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts.OpenDocument
import androidx.activity.result.contract.ActivityResultContracts.OpenMultipleDocuments
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import kotlinx.coroutines.delay

@Composable
internal fun MediaScreen(initialUri: Uri?, onBack: () -> Unit) {
    val context = LocalContext.current
    var queue by remember { mutableStateOf(if (initialUri != null) listOf(initialUri) else emptyList()) }
    var index by remember { mutableIntStateOf(0) }
    var playing by remember { mutableStateOf(false) }
    var position by remember { mutableIntStateOf(0) }
    var duration by remember { mutableIntStateOf(0) }
    var prepared by remember { mutableStateOf(false) }
    var message by remember { mutableStateOf("") }
    var video by remember { mutableStateOf<VideoView?>(null) }
    var loop by remember { mutableStateOf(false) }
    var name by remember { mutableStateOf("") }
    val current = queue.getOrNull(index)
    val chooseOne = rememberLauncherForActivityResult(OpenDocument()) { uri ->
        if (uri != null) { queue = listOf(uri); index = 0; prepared = false; playing = false; message = "" }
    }
    val chooseMany = rememberLauncherForActivityResult(OpenMultipleDocuments()) { uris ->
        if (uris.isNotEmpty()) { queue = uris.take(200); index = 0; prepared = false; playing = false; message = "" }
    }
    LaunchedEffect(current) {
        val uri = current ?: return@LaunchedEffect
        name = runCatching {
            context.contentResolver.query(uri, arrayOf(android.provider.OpenableColumns.DISPLAY_NAME),
                null, null, null)?.use { c -> if (c.moveToFirst()) c.getString(0) else null }
        }.getOrNull() ?: uri.lastPathSegment.orEmpty()
    }
    LaunchedEffect(playing, current) {
        while (playing) {
            val v = video
            if (v != null) {
                runCatching { position = v.currentPosition; duration = v.duration.coerceAtLeast(0) }
                if (duration > 0 && position >= duration - 250) {
                    if (index + 1 < queue.size) index++
                    else if (loop) index = 0
                    else playing = false
                }
            }
            delay(350)
        }
    }
    DisposableEffect(Unit) {
        onDispose { runCatching { video?.stopPlayback() } }
    }
    BackHandler { onBack() }
    ToolScreen("Media", if (queue.isEmpty()) "No media selected" else "$name · ${index + 1}/${queue.size}", onBack, actions = {
        TextButton(onClick = { chooseOne.launch(arrayOf("audio/*", "video/*")) }) { Text("Open") }
        TextButton(onClick = { chooseMany.launch(arrayOf("audio/*", "video/*")) }) { Text("Queue") }
    }) {
        MessageBanner(message) { message = "" }
        if (current == null) {
            Column(Modifier.fillMaxWidth().weight(1f).verticalScroll(rememberScrollState()).padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp)) {
                EmptyState("Native media playback", "Open audio or video from device storage, build a local queue, scrub, loop and play in the background while the app stays open.")
                ActionButton("Open media file", primary = true) { chooseOne.launch(arrayOf("audio/*", "video/*")) }
                ActionButton("Pick a queue") { chooseMany.launch(arrayOf("audio/*", "video/*")) }
            }
            return@ToolScreen
        }
        Column(Modifier.fillMaxWidth().weight(1f).verticalScroll(rememberScrollState()).padding(12.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Box(Modifier.fillMaxWidth().heightIn(min = 220.dp, max = 360.dp)
                .background(Color(0xFF121218)), contentAlignment = Alignment.Center) {
                key(current) {
                    AndroidView(factory = { ctx ->
                        VideoView(ctx).apply {
                            val controller = MediaController(ctx)
                            controller.setAnchorView(this)
                            setMediaController(controller)
                            setVideoURI(current)
                            setOnPreparedListener { mp ->
                                prepared = true
                                duration = mp.duration.coerceAtLeast(0)
                                if (playing) start()
                            }
                            setOnCompletionListener {
                                playing = false
                                if (loop && queue.size == 1) { start(); playing = true }
                                else if (index + 1 < queue.size) index++ else playing = false
                            }
                            setOnErrorListener { _, _, _ ->
                                message = "This media format could not be decoded by the device"
                                playing = false
                                true
                            }
                            video = this
                        }
                    }, modifier = Modifier.fillMaxSize())
                }
            }
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                ActionButton(if (playing) "Pause" else "Play", primary = true, enabled = prepared) {
                    val v = video ?: return@ActionButton
                    if (playing) { v.pause(); playing = false }
                    else {
                        if (prepared && position >= duration - 250) v.seekTo(0)
                        v.start(); playing = true
                    }
                }
                ActionButton("Back 10s", enabled = prepared) {
                    video?.let { v -> v.seekTo((v.currentPosition - 10_000).coerceAtLeast(0)); position = v.currentPosition }
                }
                ActionButton("+10s", enabled = prepared) {
                    video?.let { v -> v.seekTo((v.currentPosition + 10_000).coerceAtMost(v.duration.coerceAtLeast(0))); position = v.currentPosition }
                }
                ActionButton(if (loop) "Loop on" else "Loop off") { loop = !loop }
            }
            if (duration > 0 && prepared) {
                val fraction = (position.toFloat() / duration).coerceIn(0f, 1f)
                Slider(value = fraction, onValueChange = { value ->
                    val target = (value * duration).toInt()
                    video?.seekTo(target); position = target
                }, valueRange = 0f..1f)
                Text("${formatTime(position)} / ${formatTime(duration)}", style = MaterialTheme.typography.labelMedium)
            } else if (!prepared) {
                LinearProgressIndicator(Modifier.fillMaxWidth())
            }
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                ActionButton("Previous", enabled = index > 0) { index--; prepared = false; playing = false }
                ActionButton("Next", enabled = index + 1 < queue.size) { index++; prepared = false; playing = false }
            }
            if (queue.size > 1) {
                Text("Queue", style = MaterialTheme.typography.titleSmall)
                queue.forEachIndexed { i, uri ->
                    TextButton(onClick = { index = i; prepared = false; playing = false }) {
                        Text("${i + 1}. ${uri.lastPathSegment?.substringAfterLast('/') ?: uri.toString()}" +
                            if (i == index) " · playing" else "")
                    }
                }
            }
        }
    }
}

private fun formatTime(ms: Int): String {
    val total = (ms / 1000).coerceAtLeast(0)
    val h = total / 3600; val m = (total % 3600) / 60; val s = total % 60
    return if (h > 0) "%d:%02d:%02d".format(h, m, s) else "%d:%02d".format(m, s)
}
