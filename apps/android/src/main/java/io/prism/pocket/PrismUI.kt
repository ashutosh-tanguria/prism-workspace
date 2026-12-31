package io.prism.pocket

import android.content.ContentValues
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Environment
import android.provider.MediaStore
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.content.FileProvider
import java.io.File
import java.security.MessageDigest

internal fun ByteArray.sha256Hex(): String =
    MessageDigest.getInstance("SHA-256").digest(this).joinToString("") { "%02x".format(it) }

internal fun File.sha256Hex(): String {
    val md = MessageDigest.getInstance("SHA-256")
    inputStream().use { input ->
        val buf = ByteArray(65536)
        while (true) {
            val n = input.read(buf)
            if (n <= 0) break
            md.update(buf, 0, n)
        }
    }
    return md.digest().joinToString("") { "%02x".format(it) }
}

internal fun shareBytes(context: Context, bytes: ByteArray, name: String, mime: String): Uri {
    val dir = File(context.cacheDir, "share/${java.util.UUID.randomUUID()}")
    check(dir.mkdirs()) { "Cannot create share directory" }
    val file = File(dir, safeFileName(name))
    try {
        file.writeBytes(bytes)
    } catch (e: Exception) {
        file.delete()
        dir.delete()
        throw e
    }
    return FileProvider.getUriForFile(context, context.packageName + ".files", file)
}

internal fun launchShare(context: Context, uri: Uri, mime: String, title: String = "Share") {
    val send = Intent(Intent.ACTION_SEND).apply {
        type = mime.ifBlank { "*/*" }
        putExtra(Intent.EXTRA_STREAM, uri)
        addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
    }
    context.startActivity(Intent.createChooser(send, title))
}

@Composable
internal fun GlassCard(
    modifier: Modifier = Modifier,
    onClick: (() -> Unit)? = null,
    padding: Int = 16,
    content: @Composable ColumnScope.() -> Unit
) {
    val colors = MaterialTheme.colorScheme
    val base = modifier
        .clip(RoundedCornerShape(24.dp))
        .background(Brush.linearGradient(listOf(
            colors.primary.copy(alpha = .13f), colors.surface.copy(alpha = .72f))))
        .border(BorderStroke(1.dp, colors.primary.copy(alpha = .22f)), RoundedCornerShape(24.dp))
    val clickable = if (onClick != null) base.clickable(onClick = onClick) else base
    Column(clickable.padding(padding.dp), content = content)
}

@Composable
internal fun ToolHeader(title: String, subtitle: String = "", onBack: () -> Unit, actions: @Composable RowScope.() -> Unit = {}) {
    val colors = MaterialTheme.colorScheme
    Surface(color = colors.surface.copy(alpha = .94f), tonalElevation = 2.dp) {
        Column(Modifier.fillMaxWidth().statusBarsPadding()) {
            Row(Modifier.fillMaxWidth().padding(horizontal = 8.dp, vertical = 6.dp),
                verticalAlignment = Alignment.CenterVertically) {
                TextButton(onClick = onBack) { Text("Back") }
                Column(Modifier.weight(1f)) {
                    Text(title, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold,
                        maxLines = 1, overflow = TextOverflow.Ellipsis)
                    if (subtitle.isNotBlank()) Text(subtitle, style = MaterialTheme.typography.labelSmall,
                        color = colors.onSurfaceVariant, maxLines = 1, overflow = TextOverflow.Ellipsis)
                }
                Row(Modifier.widthIn(max = 190.dp).horizontalScroll(rememberScrollState()),
                    verticalAlignment = Alignment.CenterVertically, content = actions)
            }
            HorizontalDivider(color = colors.outline.copy(alpha = .22f))
        }
    }
}

@Composable
internal fun ToolScreen(title: String, subtitle: String = "", onBack: () -> Unit,
                       actions: @Composable RowScope.() -> Unit = {}, content: @Composable ColumnScope.() -> Unit) {
    val colors = MaterialTheme.colorScheme
    Column(Modifier.fillMaxSize().background(Brush.verticalGradient(listOf(colors.surface, colors.background)))
        .navigationBarsPadding()) {
        ToolHeader(title, subtitle, onBack, actions)
        Column(Modifier.fillMaxWidth().weight(1f), content = content)
    }
}

@Composable
internal fun ChipRow(content: @Composable RowScope.() -> Unit) {
    Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()).padding(horizontal = 12.dp),
        horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
        content()
    }
}

@Composable
internal fun SmallChip(label: String, selected: Boolean, enabled: Boolean = true, onClick: () -> Unit) {
    FilterChip(selected = selected, onClick = onClick, enabled = enabled, label = { Text(label, fontSize = 12.sp) })
}

@Composable
internal fun ActionButton(label: String, enabled: Boolean = true, primary: Boolean = false, onClick: () -> Unit) {
    if (primary) Button(onClick = onClick, enabled = enabled, modifier = Modifier.heightIn(min = 44.dp)) {
        Text(label, maxLines = 1)
    } else OutlinedButton(onClick = onClick, enabled = enabled, modifier = Modifier.heightIn(min = 44.dp)) {
        Text(label, maxLines = 1)
    }
}

@Composable
internal fun LabeledSlider(label: String, value: Float, range: ClosedFloatingPointRange<Float>,
                          onChange: (Float) -> Unit, valueText: String = "") {
    Column(Modifier.fillMaxWidth()) {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Text(label, style = MaterialTheme.typography.labelLarge)
            if (valueText.isNotBlank()) Text(valueText, style = MaterialTheme.typography.labelMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        Slider(value = value.coerceIn(range.start, range.endInclusive), onValueChange = onChange, valueRange = range)
    }
}

@Composable
internal fun EmptyState(title: String, detail: String) {
    GlassCard(Modifier.fillMaxWidth().padding(16.dp)) {
        Text(title, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
        Spacer(Modifier.height(4.dp))
        Text(detail, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
    }
}

@Composable
internal fun MessageBanner(message: String, onDismiss: () -> Unit) {
    if (message.isBlank()) return
    Surface(shape = RoundedCornerShape(16.dp), color = MaterialTheme.colorScheme.primary.copy(alpha = .16f),
        modifier = Modifier.fillMaxWidth().padding(horizontal = 12.dp, vertical = 4.dp)) {
        Row(Modifier.padding(horizontal = 12.dp, vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
            Text(message, Modifier.weight(1f), style = MaterialTheme.typography.bodySmall, maxLines = 3,
                overflow = TextOverflow.Ellipsis)
            TextButton(onClick = onDismiss) { Text("OK") }
        }
    }
}

internal fun formatBytes(bytes: Long): String = when {
    bytes < 0 -> "size unknown"
    bytes < 1024 -> "$bytes B"
    bytes < 1024 * 1024 -> "%.1f KiB".format(bytes / 1024.0)
    bytes < 1024L * 1024 * 1024 -> "%.1f MiB".format(bytes / (1024.0 * 1024))
    else -> "%.2f GiB".format(bytes / (1024.0 * 1024 * 1024))
}

internal fun safeFileName(name: String, fallback: String = "PRISM"): String =
    name.replace(Regex("[^A-Za-z0-9._ ()-]"), "_").take(120).trim().trim('.').ifBlank { fallback }

internal fun mimeForName(name: String): String {
    val ext = name.substringAfterLast('.', "").lowercase()
    return android.webkit.MimeTypeMap.getSingleton().getMimeTypeFromExtension(ext) ?: when (ext) {
        "pdf" -> "application/pdf"
        "docx" -> "application/vnd.openxmlformats-officedocument.wordprocessingml.document"
        "xlsx" -> "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet"
        "pptx" -> "application/vnd.openxmlformats-officedocument.presentationml.presentation"
        "md", "txt", "csv", "json" -> "text/plain"
        else -> "application/octet-stream"
    }
}

internal fun saveToDownloads(context: Context, bytes: ByteArray, displayName: String, mime: String): Uri {
    return DocumentImaging.saveBytes(context, bytes, displayName, mime, "Download/PRISM")
}

internal fun destinationLabel(images: Boolean = false): String = when {
    Build.VERSION.SDK_INT < Build.VERSION_CODES.Q -> "Files / Exports"
    images -> "Pictures/PRISM"
    else -> "Downloads/PRISM"
}

@Composable
internal fun rememberEditGuard(dirty: Boolean, busy: Boolean): (() -> Unit) -> Unit {
    var pending by remember { mutableStateOf<(() -> Unit)?>(null) }
    pending?.let { proceed ->
        AlertDialog(onDismissRequest = { pending = null },
            title = { Text("Discard unsaved edits?") },
            text = { Text("Save a copy before leaving to keep your changes.") },
            confirmButton = { TextButton(enabled = !busy, onClick = { pending = null; proceed() }) { Text("Discard") } },
            dismissButton = { TextButton(onClick = { pending = null }) { Text("Keep editing") } })
    }
    return { action -> if (!busy) { if (dirty) pending = action else action() } }
}
