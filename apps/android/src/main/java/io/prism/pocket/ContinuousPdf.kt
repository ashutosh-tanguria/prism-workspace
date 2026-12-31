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
    source: String, store: android.content.SharedPreferences, pages: Int, initialPage: Int,
    renderPage: (Int) -> Bitmap, openPage: (Int) -> Unit, rememberPage: (Int) -> Unit,
    modifier: Modifier = Modifier
) {
    if (pages <= 0) return
    key(source, pages) {
        val state = rememberLazyListState(initialFirstVisibleItemIndex = initialPage.coerceIn(0, pages - 1))
        val decoder = remember { Mutex() }
        val cache = remember {
            object : android.util.LruCache<Int, Bitmap>(24 * 1024 * 1024) {
                override fun sizeOf(key: Int, value: Bitmap) = value.allocationByteCount
            }
        }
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
        var touched by remember { mutableStateOf(false) }
        LaunchedEffect(current, state.isScrollInProgress) {
            if (state.isScrollInProgress) {
                touched = true
            } else if (touched) {
                touched = false
                rememberPage(current)
            }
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
                    var bitmap by remember { mutableStateOf(cache.get(page)) }
                    var failed by remember { mutableStateOf(false) }
                    var retry by remember { mutableIntStateOf(0) }
                    LaunchedEffect(page, retry) {
                        failed = false
                        try {
                            bitmap = cache.get(page) ?: decoder.withLock {
                                withContext(Dispatchers.IO) { renderPage(page).also { cache.put(page, it) } }
                            }
                        } catch (cancelled: CancellationException) {
                            throw cancelled
                        } catch (_: Exception) {
                            failed = true
                        }
                    }
                    Surface(shape = RoundedCornerShape(4.dp), color = MaterialTheme.colorScheme.surfaceVariant) {
                        Column(Modifier.fillMaxWidth()) {
                            val image = bitmap
                            if (image != null) {
                                val layer = remember(source,page) {
                                    store.getString("identity.$source",null)?.let { "paired.$it.${page+1}" }
                                        ?: store.getString("preview.$source.$page",null)
                                }
                                val marks = remember(source,page) { layer?.let { loadMarks(store,it) }.orEmpty() }
                                val objects = remember(source,page) { layer?.let { loadObjects(store,it) }.orEmpty() }
                                ZoomPage(image, page, marks, objects)
                            }
                            else Box(Modifier.fillMaxWidth().aspectRatio(.707f).background(MaterialTheme.colorScheme.surface),
                                contentAlignment = Alignment.Center) {
                                if (failed) TextButton(onClick = { retry++ }) { Text("Retry page ${page + 1}") }
                                else Text("Loading page ${page + 1}…", style = MaterialTheme.typography.labelMedium)
                            }

                        }
                    }
                }
            }
        }
    }
}
