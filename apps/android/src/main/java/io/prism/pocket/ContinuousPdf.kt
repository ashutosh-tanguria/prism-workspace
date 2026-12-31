package io.prism.pocket

import android.graphics.Bitmap
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext

/** Bounded continuous preview. LazyColumn owns only its visible/nearby page compositions.
 *  Higher-resolution rendering and annotation layers remain in the per-page Pure reader.
 *  All page decoding is serialized and performed away from Compose's UI thread.
 */
@Composable
internal fun ContinuousPdf(
    source: String, pages: Int, initialPage: Int,
    renderPage: (Int) -> Bitmap, openPage: (Int) -> Unit, rememberPage: (Int) -> Unit,
    modifier: Modifier = Modifier
) {
    if (pages <= 0) return
    key(source, pages) {
        val state = rememberLazyListState(initialFirstVisibleItemIndex = initialPage.coerceIn(0, pages - 1))
        val decoder = remember { Mutex() }
        val scope = rememberCoroutineScope()
        val current by remember {
            derivedStateOf {
                val layout = state.layoutInfo
                layout.visibleItemsInfo.maxByOrNull { item ->
                    minOf(item.offset + item.size, layout.viewportEndOffset) -
                        maxOf(item.offset, layout.viewportStartOffset)
                }?.index ?: state.firstVisibleItemIndex.coerceIn(0, pages - 1)
            }
        }
        LaunchedEffect(current, state.isScrollInProgress) {
            if (!state.isScrollInProgress) rememberPage(current)
        }
        Column(modifier.padding(horizontal = 6.dp)) {
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                TextButton(enabled = current > 0, onClick = {
                    scope.launch { state.scrollToItem((current - 1).coerceAtLeast(0)) }
                }) { Text("Prev") }
                Text("${current + 1} / $pages", Modifier.weight(1f), style = MaterialTheme.typography.labelMedium)
                TextButton(enabled = current + 1 < pages, onClick = {
                    scope.launch { state.scrollToItem((current + 1).coerceAtMost(pages - 1)) }
                }) { Text("Next") }
                TextButton(onClick = { openPage(current) }) { Text("Pure / ink") }
            }
            LazyColumn(state = state, modifier = Modifier.fillMaxSize(),
                verticalArrangement = Arrangement.spacedBy(6.dp),
                contentPadding = PaddingValues(bottom = 12.dp)) {
                // Count overload avoids building a giant list of page numbers in memory.
                items(pages, key = { it }) { page ->
                    var bitmap by remember { mutableStateOf<Bitmap?>(null) }
                    var failed by remember { mutableStateOf(false) }
                    var retry by remember { mutableIntStateOf(0) }
                    LaunchedEffect(page, retry) {
                        failed = false
                        try {
                            bitmap = decoder.withLock { withContext(Dispatchers.IO) { renderPage(page) } }
                        } catch (cancelled: CancellationException) {
                            throw cancelled
                        } catch (_: Exception) {
                            failed = true
                        }
                    }
                    Surface(shape = RoundedCornerShape(12.dp), color = MaterialTheme.colorScheme.surfaceVariant) {
                        Column(Modifier.fillMaxWidth()) {
                            val image = bitmap
                            if (image != null) ZoomPage(image, page)
                            else Box(Modifier.fillMaxWidth().aspectRatio(.707f).background(MaterialTheme.colorScheme.surface),
                                contentAlignment = Alignment.Center) {
                                if (failed) TextButton(onClick = { retry++ }) { Text("Retry page ${page + 1}") }
                                else Text("Loading page ${page + 1}…", style = MaterialTheme.typography.labelMedium)
                            }
                            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                                Text("Page ${page + 1}", Modifier.weight(1f), style = MaterialTheme.typography.labelSmall)
                                TextButton(onClick = { openPage(page) }) { Text("Open") }
                            }
                        }
                    }
                }
            }
        }
    }
}
