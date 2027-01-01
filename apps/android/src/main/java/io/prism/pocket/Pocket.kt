package io.prism.pocket

import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.snap
import androidx.compose.animation.core.spring
import androidx.compose.ui.platform.LocalContext
import android.provider.Settings
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import android.content.*
import android.graphics.*
import android.graphics.pdf.*
import android.net.ConnectivityManager
import android.net.Network
import android.net.Uri
import android.os.Bundle
import android.provider.OpenableColumns
import android.widget.*
import androidx.activity.ComponentActivity
import androidx.activity.compose.*
import androidx.activity.result.contract.ActivityResultContracts.*
import androidx.compose.foundation.*
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.ui.semantics.Role
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.unit.dp
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.luminance
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.sp
import androidx.compose.ui.Alignment
import androidx.compose.ui.viewinterop.AndroidView
import kotlinx.coroutines.*
import java.io.*

@Composable
internal fun motionAllowed(): Boolean {
    val context = LocalContext.current
    return remember {
        runCatching {
            Settings.Global.getFloat(context.contentResolver, Settings.Global.ANIMATOR_DURATION_SCALE, 1f) > 0f
        }.getOrDefault(true)
    }
}

private sealed interface PocketRoute {
    data class Scanner(val sessionId: String? = null) : PocketRoute
    data class PdfStudio(val bytes: ByteArray? = null, val name: String = "Document.pdf") : PocketRoute
    data class Spaces(val card: String? = null, val board: String? = null) : PocketRoute
    data object Files : PocketRoute
    data object Search : PocketRoute
    data object Transfers : PocketRoute
    data class ImageEditor(val uri: Uri? = null) : PocketRoute
    data class Media(val uri: Uri? = null) : PocketRoute
    data class Docx(val uri: Uri? = null) : PocketRoute
    data class Sheets(val uri: Uri? = null) : PocketRoute
}

class Pocket:ComponentActivity(){
    private val prefs by lazy { getSharedPreferences("local",0) }
    private val incoming by lazy { File(filesDir,"Incoming") }
    private val cr get()=contentResolver
    private fun info(u:Uri):Pair<String,Long>{
        if(u.scheme=="file")return File(u.path!!).let{it.name to it.length()}
        return cr.query(u,arrayOf(OpenableColumns.DISPLAY_NAME,OpenableColumns.SIZE),null,null,null)?.use {
            if(it.moveToFirst()) (it.getString(0)?:"File") to (if(it.isNull(1))-1 else it.getLong(1)) else null
        }?:"File" to -1L
    }
    private fun image(u:Uri)=ImageDecoder.decodeBitmap(ImageDecoder.createSource(cr,u)){decoder,i,_->
        decoder.allocator=ImageDecoder.ALLOCATOR_SOFTWARE
        decoder.setTargetSampleSize(((maxOf(i.size.width,i.size.height)+1799)/1800).coerceAtLeast(1))
    }
    private fun render(u:Uri,page:Int, maxPixels:Int=1700): Pair<Bitmap,Int> {
        val fd=cr.openFileDescriptor(u,"r") ?: error("File is unavailable")
        val renderer=try { PdfRenderer(fd) } catch(e: Exception) { fd.close(); throw e }
        return renderer.use { doc ->
            doc.openPage(page.coerceIn(0, doc.pageCount - 1)).use { p ->
                val scale=maxPixels.toFloat()/maxOf(p.width,p.height).coerceAtLeast(1)
                val b=Bitmap.createBitmap((p.width*scale).toInt().coerceAtLeast(1),
                    (p.height*scale).toInt().coerceAtLeast(1),Bitmap.Config.ARGB_8888)
                try { b.eraseColor(Color.WHITE); p.render(b,null,null,PdfRenderer.Page.RENDER_MODE_FOR_DISPLAY) }
                catch (e: Exception) { b.recycle(); throw e }
                b to doc.pageCount
            }
        }
    }
    private fun makePdf(out:Uri,images:List<Uri>){
        val doc=PdfDocument();try{
            images.forEachIndexed{i,u->
                val im=image(u)
                val p=doc.startPage(PdfDocument.PageInfo.Builder(im.width,im.height,i+1).create())
                p.canvas.drawBitmap(im,0f,0f,null);doc.finishPage(p)
            }
            cr.openOutputStream(out)!!.use{doc.writeTo(it)}
        }finally{doc.close()}
    }
    override fun onCreate(savedInstanceState:Bundle?){
        super.onCreate(savedInstanceState)
        @Suppress("DEPRECATION")
        val launch=(intent.data?:intent.getParcelableExtra<Uri>(Intent.EXTRA_STREAM))?.takeIf{it.scheme=="content"}
        setContent{
            var style by remember{mutableIntStateOf(prefs.getInt("theme",0))}
            MaterialTheme(colorScheme=glass(style)){
                Interface(launch,style){style=it;prefs.edit().putInt("theme",style).apply()}
            }
        }
    }
    @Composable fun Interface(start:Uri?,style:Int,theme:(Int)->Unit){
        val scope=rememberCoroutineScope()
        var uri by remember{mutableStateOf(start)}
        var tab by remember{mutableIntStateOf(if(start==null)0 else 1)}
        var status by remember{mutableStateOf("")}
        var images by remember{mutableStateOf(listOf<Uri>())}
        var receiveBoard by remember { mutableStateOf<SpaceBoard?>(null) }
        var receiveChoices by remember { mutableStateOf<List<SpaceBoard>?>(null) }
        var invitation by remember{mutableStateOf("")}
        var internetAllowed by remember(invitation) { mutableStateOf(false) }
        var active by remember{mutableStateOf<Direct?>(null)}
        var items by remember{mutableStateOf(incoming.listFiles()?.filter{!it.name.endsWith(".part")}.orEmpty())}
        var filename by remember{mutableStateOf("")}
        var mime by remember{mutableStateOf("")}
        var body by remember{mutableStateOf("")}
        var bitmap by remember(uri){mutableStateOf<Bitmap?>(null)}
        var deck by remember(uri) { mutableStateOf<Deck?>(null) }
        var pure by remember(uri) { mutableStateOf(false) }
        var targetReader by remember { mutableStateOf<Pair<Uri, Int>?>(null) }
        val requested = targetReader?.takeIf { it.first == uri }
        var autoOpen by remember(uri) { mutableStateOf(requested == null) }
        var page by remember(uri) { mutableIntStateOf(requested?.second ?: prefs.getInt("reader.page.$uri", 0).coerceAtLeast(0)) }
        var pages by remember(uri){mutableIntStateOf(0)}
        var edit by remember{mutableStateOf(false)}
        var continuous by remember(uri){mutableStateOf(true)}
        var route by remember { mutableStateOf<PocketRoute?>(null) }
        fun work(task:suspend ()->Unit){
            scope.launch{
                try{withContext(Dispatchers.IO){task()}}
                catch(e:Exception){status=e.message?.take(110)?:"Cannot access this file"}
            }
        }
        val wireless = remember { Wireless(applicationContext) }
        var paired by remember { mutableStateOf(wireless.code.isNotEmpty()) }
        var progress by remember { mutableStateOf("") }
        var syncing by remember { mutableStateOf(false) }
        var cycle by remember { mutableIntStateOf(0) }
        var syncOptions by remember { mutableStateOf(false) }
        var cancelSync by remember { mutableStateOf<java.util.concurrent.atomic.AtomicBoolean?>(null) }
        if (syncOptions) {
            var paths by remember { mutableStateOf(wireless.paths) }
            var unmetered by remember { mutableStateOf(wireless.unmetered) }
            var saving by remember { mutableStateOf(false) }
            var error by remember { mutableStateOf("") }
            AlertDialog(onDismissRequest = { if (!saving) syncOptions = false },
                title = { Text("Sync settings") },
                text = {
                    Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        Text("One file or folder per line, relative to the library. Leave blank for all files. Excluded copies stay on both devices.")
                        OutlinedTextField(paths, { paths = it }, label = { Text("Paths to sync") },
                            placeholder = { Text("Phone/Notes\nLectures/Math") }, minLines = 3, maxLines = 6)
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Checkbox(unmetered, { unmetered = it })
                            Text("Only start on unmetered networks")
                        }
                        if (error.isNotBlank()) Text(error, color = MaterialTheme.colorScheme.error)
                    }
                },
                confirmButton = { TextButton(enabled = !saving, onClick = {
                    saving = true
                    scope.launch {
                        try {
                            withContext(Dispatchers.IO) { wireless.configure(paths, unmetered) }
                            syncOptions = false
                            if (paired) cycle++
                        } catch (e: Exception) { error = e.message ?: "Could not save" }
                        finally { saving = false }
                    }
                }) { Text("Apply") } },
                dismissButton = { TextButton(enabled = !saving, onClick = { syncOptions = false }) { Text("Cancel") } })
        }
        var showLibrary by remember { mutableStateOf(false) }
        var library by remember { mutableStateOf(emptyList<File>()) }
        val chooseSync = rememberLauncherForActivityResult(OpenDocumentTree()) { tree ->
            if (tree!=null) work {
                wireless.select(tree)
                withContext(Dispatchers.Main) { cycle++ }
            }
        }
        LaunchedEffect(paired,cycle) {
            if (paired) {
                // Re-register after app updates or OS job cleanup so periodic sync
                // remains available without re-pairing.
                wireless.ensureScheduled()
                library=withContext(Dispatchers.IO) { wireless.files() }
                progress = ""
                syncing=true
                val stop = java.util.concurrent.atomic.AtomicBoolean()
                cancelSync = stop
                try {
                    status = withContext(Dispatchers.IO) {
                        val owner = coroutineContext[kotlinx.coroutines.Job]
                        runCatching { wireless.run(progress = { i, n -> progress = "$i / $n" }) { !stop.get() && owner?.isActive != false } }.getOrElse { wireless.status }
                    }
                } finally {
                    cancelSync = null
                    syncing=false
                    if (wireless.code.isNotEmpty()) library=withContext(Dispatchers.IO) {
                        wireless.files()
                    }
                }
            } else library=emptyList()
        }
        // Reconcile automatically after a network change or reconnect.
        val networkTrigger = remember { longArrayOf(System.nanoTime()) }
        DisposableEffect(paired) {
            if (!paired) return@DisposableEffect onDispose {}
            val cm = applicationContext.getSystemService(ConnectivityManager::class.java)
            val callback = object : ConnectivityManager.NetworkCallback() {
                override fun onAvailable(network: Network) {
                    scope.launch {
                        val now = System.nanoTime()
                        if (!syncing && now - networkTrigger[0] > 2_000_000_000L) {
                            networkTrigger[0] = now
                            cycle++
                        }
                    }
                }
            }
            val registered = runCatching { cm.registerDefaultNetworkCallback(callback) }.isSuccess
            onDispose { if (registered) runCatching { cm.unregisterNetworkCallback(callback) } }
        }
        var recent by remember { mutableStateOf(prefs.getString("recent.reader", null)) }
        var bundleFiles by remember { mutableStateOf(emptyList<Uri>()) }
        var bundleTree by remember { mutableStateOf<Uri?>(null) }
        val chooseBatch = rememberLauncherForActivityResult(OpenMultipleDocuments()) {
            if (it.isNotEmpty()) { bundleFiles = it; bundleTree = null }
        }
        val chooseTree = rememberLauncherForActivityResult(OpenDocumentTree()) {
            if (it != null) { bundleTree = it; bundleFiles = emptyList() }
        }
        fun sendPrepared(prepare: () -> File) {
            val code = invitation
            val link = Direct(internetAllowed)
            active = link
            status = "Preparing transfer…"
            work {
                try {
                    val file = prepare()
                    try {
                        link.join(code,incoming,true,file.name,file.length(),{file.inputStream()}) { status=it }
                        status = "Transfer verified"
                        invitation = ""
                    } finally { file.delete() }
                } finally { active = null }
            }
        }
        val pick=rememberLauncherForActivityResult(OpenDocument()){it?.let{
            runCatching { cr.takePersistableUriPermission(it, Intent.FLAG_GRANT_READ_URI_PERMISSION) }
            uri=it;showLibrary=false;tab=1
        }}
        val select=rememberLauncherForActivityResult(OpenMultipleDocuments()){images=it.take(24)}
        val pdf=rememberLauncherForActivityResult(CreateDocument("application/pdf")){out->if(out!=null)work{makePdf(out,images);status="PDF exported"}}
        val save=rememberLauncherForActivityResult(CreateDocument("text/plain")){out->if(out!=null)work{cr.openOutputStream(out)!!.bufferedWriter().use{it.write(body)};status="Copy saved"}}
        val export=rememberLauncherForActivityResult(CreateDocument("application/octet-stream")){out->if(out!=null)work{cr.openInputStream(uri!!)!!.use{src->cr.openOutputStream(out)!!.use{src.copyTo(it)}};status="Exported"}}
        var scanningQr by remember { mutableStateOf(false) }
        var manual by remember { mutableStateOf(false) }
        var help by remember { mutableStateOf(false) }
        var outgoing by remember { mutableStateOf<Uri?>(null) }
        var outgoingName by remember { mutableStateOf("") }
        val chooseOutgoing = rememberLauncherForActivityResult(OpenDocument()) { selected ->
            if (selected != null) {
                outgoing = selected
                outgoingName = "file"
                work {
                    val name = info(selected).first
                    if (outgoing == selected) outgoingName = name
                }
            }
        }
        fun acceptCode(raw: String) {
            invitation = raw.trim().take(1024)
            status = ""
            outgoing = null
            bundleFiles = emptyList()
            bundleTree = null
        }
        // Keep the reader position current for handoff.
        LaunchedEffect(uri, page, pages) {
            val u = uri
            if (u != null && pages > 0) {
                prefs.edit().putInt("reader.page.$u", page.coerceIn(0, pages - 1)).apply()
            }
        }
        LaunchedEffect(uri,page){
            val u=uri?:return@LaunchedEffect
            targetReader = null
            val requestedPage=page
            body="";bitmap=null;edit=false;mime="";status=""
            data class Preview(val name:String,val type:String,val image:Bitmap?=null,
                val count:Int=0,val text:String="",val editable:Boolean=false,val warning:String="",val slides:Deck?=null)
            try {
                val preview=withContext(Dispatchers.IO) {
                    val (n,size)=info(u)
                    val ext=n.substringAfterLast('.').lowercase()
                    val type=cr.getType(u)?:android.webkit.MimeTypeMap.getSingleton().getMimeTypeFromExtension(ext).orEmpty()
                    when {
                        type=="application/pdf"||ext=="pdf" -> {
                            val (img,count)=render(u,requestedPage); Preview(n,type,img,count)
                        }
                        ext == "odp" || type == "application/vnd.oasis.opendocument.presentation" -> {
                            val slides = deck ?: requireNotNull(cr.openInputStream(u)).use {
                                TextDeck(OpenDocument.slides(DocumentImaging.readBounded(it)))
                            }
                            Preview(n,type,slides.render(requestedPage.coerceIn(0,slides.count-1),1700),
                                slides.count, slides=slides, warning="ODP text view · images and layout omitted")
                        }
                        ext in setOf("odt","docx") -> Preview(n,type,text="Open in Docs to read or edit a content copy")
                        ext in setOf("ods","xlsx") -> Preview(n,type,text="Open in Sheets to read or edit a content copy")
                        ext == "pptx" || type == "application/vnd.openxmlformats-officedocument.presentationml.presentation" -> {
                            val slides = deck ?: requireNotNull(cr.openInputStream(u)).use { SlideDeck(it) }
                            Preview(n, type, slides.render(requestedPage.coerceIn(0, slides.count - 1), 1700),
                                slides.count, slides = slides)
                        }
                        ext == "ppt" || type == "application/vnd.ms-powerpoint" -> {
                            val slides = deck ?: requireNotNull(cr.openInputStream(u)).use { TextDeck(it) }
                            Preview(n, type, slides.render(requestedPage.coerceIn(0, slides.count - 1), 1700),
                                slides.count, slides = slides, warning = "Legacy PPT text view · limited layout and media")
                        }
                        type.startsWith("image/") -> Preview(n,type,image(u))
                        type.startsWith("audio/")||type.startsWith("video/") -> Preview(n,type)
                        ext=="prismspace" -> Preview(n,type,text="Portable Space • Import to open a local copy")
                        ext=="zip" -> Preview(n,type,text=java.util.zip.ZipInputStream(cr.openInputStream(u)).use {
                            it.nextEntry?.name?.let { name -> "First entry • $name" } ?: "Empty ZIP"
                        })
                        type.startsWith("text/")||ext in listOf("json","md","xml","kt","rs","js","csv","yaml","py","txt","toml") -> {
                            val buf=ByteArray(524289);var count=0
                            cr.openInputStream(u)!!.use { input -> while(count<buf.size) {
                                val r=input.read(buf,count,buf.size-count);if(r<=0)break;count+=r
                            } }
                            Preview(n,type,text=String(buf,0,count,Charsets.UTF_8),editable=count<buf.size,
                                warning=if(count==buf.size)"Preview limited to 512 KiB" else "")
                        }
                        else -> Preview(n,type,text="No native preview • $size bytes")
                    }
                }
                filename=preview.name;mime=preview.type;bitmap=preview.image;pages=preview.count
                deck = preview.slides
                if (pages > 0) {
                    page = requestedPage.coerceIn(0, pages - 1)
                    prefs.edit().putInt("reader.page.$u", page).apply()
                    if (u.scheme == "file" || cr.persistedUriPermissions.any { it.uri == u && it.isReadPermission }) {
                        recent = u.toString()
                        prefs.edit().putString("recent.reader", recent).putString("recent.name", preview.name).apply()
                    }
                    if (autoOpen) {
                        pure = true
                        autoOpen = false
                    }
                }
                body=preview.text;edit=preview.editable;status=preview.warning
            } catch(e:CancellationException){throw e} catch(e:Exception){
                pure=false
                status="Cannot preview this page. Check file access, encryption or document limits."
            }
        }
        DisposableEffect(Unit){onDispose{active?.cancel()}}
        var previousTab by remember { mutableIntStateOf(tab) }
        val sections=listOf("Home","Files","Spaces","Tools","Connect")
        val colors=MaterialTheme.colorScheme
        SideEffect {
            val light = colors.background.luminance() > .5f
            WindowCompat.getInsetsController(window, window.decorView).apply {
                isAppearanceLightStatusBars = light
                isAppearanceLightNavigationBars = light
            }
        }
        val tabScroll = remember(tab) { ScrollState(0) }
        var menu by remember{mutableStateOf(false)}
        var search by remember{mutableStateOf("")}
        if (scanningQr) {
            BackHandler { scanningQr = false }
            Column(Modifier.fillMaxSize().background(androidx.compose.ui.graphics.Color.Black).safeDrawingPadding()) {
                TextButton(onClick = { scanningQr = false }) { Text("✕  Close", color = androidx.compose.ui.graphics.Color.White) }
                Text("Scan desktop QR", color = androidx.compose.ui.graphics.Color.White, modifier = Modifier.align(Alignment.CenterHorizontally))
                CameraScanner(false, false, onQr = {
                    scanningQr = false
                    if (it.substringBefore('|') in listOf("PR1","PR2","PR2W","PS3")) acceptCode(it)
                    else status = "Use a PRISM desktop QR"
                }, onCaptured = { bitmap, _ -> bitmap.recycle() }, onError = { status = it })
            }
            return
        }
        val activeRoute = route
        if (activeRoute != null) {
            fun openTarget(target: Uri, targetPage: Int) {
                targetReader = target to targetPage.coerceAtLeast(0)
                if (uri == target) page = targetPage.coerceAtLeast(0)
                uri = target
                continuous = true
                autoOpen = false
                showLibrary = false
                tab = 1
                route = null
            }
            when (activeRoute) {
                is PocketRoute.Scanner -> ScannerScreen(
                    initialSessionId = activeRoute.sessionId,
                    onBack = { route = null },
                    onOpenPdf = { bytes, name -> route = PocketRoute.PdfStudio(bytes, name) }
                )
                is PocketRoute.PdfStudio -> PdfStudioScreen(
                    initialBytes = activeRoute.bytes,
                    initialName = activeRoute.name,
                    onBack = { route = null }
                )
                is PocketRoute.Spaces -> SpacesScreen(
                    initialCard = activeRoute.card, initialBoard = activeRoute.board,
                    onBack = { route = null },
                    onOpenUri = ::openTarget,
                    onOpenScan = { id -> route = PocketRoute.Scanner(id) }
                )
                PocketRoute.Files -> FileManagerScreen(
                    onCard = { route = PocketRoute.Spaces(it) },
                    onScan = { route = PocketRoute.Scanner(it) },
                    onBack = { route = null },
                    onOpenUri = ::openTarget,
                    onSearch = { route = PocketRoute.Search }
                )
                PocketRoute.Transfers -> TransferHistoryScreen(
                    onBack = { route = null },
                    onOpen = { openTarget(Uri.fromFile(it), 0) }
                )
                PocketRoute.Search -> UniversalSearchScreen(
                    onNote = { id ->
                        prefs.edit().putString("notebook.active", id).apply()
                        tab = 2
                        route = null
                    },
                    onCard = { route = PocketRoute.Spaces(it) },
                    onBack = { route = null },
                    onOpenUri = ::openTarget,
                    onOpenScan = { id -> route = PocketRoute.Scanner(id) }
                )
                is PocketRoute.ImageEditor -> ImageEditorScreen(
                    initialUri = activeRoute.uri,
                    onBack = { route = null }
                )
                is PocketRoute.Media -> MediaScreen(
                    initialUri = activeRoute.uri,
                    onBack = { route = null }
                )
                is PocketRoute.Docx -> DocxScreen(
                    onBack = { route = null },
                    initialUri = activeRoute.uri
                )
                is PocketRoute.Sheets -> SheetsScreen(
                    onBack = { route = null },
                    initialUri = activeRoute.uri
                )
            }
            return
        }
        if (pure) {
            DisposableEffect(Unit) {
                val controller = WindowCompat.getInsetsController(window, window.decorView)
                val previous = controller.systemBarsBehavior
                controller.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
                controller.hide(WindowInsetsCompat.Type.systemBars())
                onDispose {
                    controller.show(WindowInsetsCompat.Type.systemBars())
                    controller.systemBarsBehavior = previous
                }
            }
            PureReader(uri.toString(), filename, bitmap, page, pages, prefs,
                turn = { next ->
                    if (next != page) bitmap = null
                    page = next
                    uri?.let { target -> prefs.edit().putInt("reader.page.$target", next).apply() }
                }, exit = { pure = false })
            return
        }
        Scaffold(bottomBar={
            Surface(
                shape = RoundedCornerShape(26.dp),
                color = colors.surface.copy(alpha = .94f),
                border = BorderStroke(1.dp,colors.primary.copy(alpha=.20f)),
                shadowElevation = 6.dp,
                modifier = Modifier.navigationBarsPadding().padding(horizontal = 10.dp, vertical = 8.dp)
            ) {
                val target = tab.toFloat()
                val motion = motionAllowed()
                val left by animateFloatAsState(target, if (motion) spring(.84f,
                    if (target < previousTab) 650f else 235f) else snap(), label = "Navigation left")
                val right by animateFloatAsState(target + 1f, if (motion) spring(.84f,
                    if (target < previousTab) 235f else 650f) else snap(), label = "Navigation right")
                Row(Modifier.fillMaxWidth().selectableGroup().padding(4.dp).drawBehind {
                    val unit = size.width / sections.size
                    drawRoundRect(colors.primary.copy(alpha = .18f), Offset(left * unit, 0f),
                        Size((right - left).coerceAtLeast(.85f) * unit, size.height),
                        CornerRadius(size.height / 2))
                }) {
                    sections.forEachIndexed { index, title ->
                        val selected = index == tab
                        Box(Modifier.weight(1f)
                            .selectable(selected = selected, interactionSource = remember { MutableInteractionSource() },
                                indication = null, role = Role.Tab, onClick = { previousTab = tab; tab = index }).heightIn(min=48.dp),
                            contentAlignment = Alignment.Center) {
                            Text(title, color = if(selected) colors.primary else colors.onSurface,
                                fontSize = 12.sp, maxLines = 1, overflow = TextOverflow.Ellipsis,
                                fontWeight = if(selected) FontWeight.Bold else FontWeight.Normal)
                        }
                    }
                }
            }
        }){padding->
            val reading = tab == 1 && pages > 0 && continuous && uri != null && !showLibrary
            if (reading) {
                val currentUri = requireNotNull(uri)
                val slides = deck
                Column(Modifier.padding(padding).fillMaxSize().background(colors.background)) {
                    Row(Modifier.padding(horizontal = 10.dp).fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                        TextButton(onClick = { pick.launch(arrayOf("*/*")) }) { Text("Open") }
                        if (library.isNotEmpty()) TextButton(onClick={showLibrary=true}) { Text("Library") }
                        Text(filename, Modifier.weight(1f), maxLines = 1, overflow = TextOverflow.Ellipsis,
                            style = MaterialTheme.typography.titleSmall)
                        TextButton(onClick = { page = prefs.getInt("reader.page.$currentUri",page).coerceIn(0,pages-1); continuous = false }) { Text("File options") }
                    }
                    if (slides != null) Text("Slide preview · simplified layouts", Modifier.padding(horizontal = 16.dp),
                        style = MaterialTheme.typography.labelSmall)
                    if (status.isNotEmpty() && status!=wireless.status) Text(status, Modifier.padding(horizontal = 16.dp))
                    ContinuousPdf(currentUri.toString(), prefs, pages, page,
                        renderPage = { index -> slides?.render(index, 1440) ?: render(currentUri, index, 1440).first },
                        openPage = { index -> if (index != page) bitmap = null; page = index; pure = true },
                        rememberPage = { prefs.edit().putInt("reader.page.$currentUri", it).apply() },
                        modifier = Modifier.fillMaxWidth().weight(1f))
                }
                return@Scaffold
            }
            Column(Modifier.padding(padding).fillMaxSize().background(Brush.linearGradient(listOf(colors.surface,colors.background,colors.background))).verticalScroll(tabScroll).padding(20.dp),verticalArrangement=Arrangement.spacedBy(12.dp)){
                Row(Modifier.fillMaxWidth(),verticalAlignment=Alignment.CenterVertically){
                    Image(androidx.compose.ui.res.painterResource(R.drawable.prism_brand), null, Modifier.size(38.dp))
                    Spacer(Modifier.width(10.dp))
                    Text("PRISM",Modifier.weight(1f),style=MaterialTheme.typography.labelLarge,color=colors.primary)
                    TextButton(onClick={theme(if(style in 5..6)0 else 5)}){Text(if(style in 5..6)"Dark" else "Light")}
                }
                if (tab != 0) Text(sections[tab],style=MaterialTheme.typography.headlineMedium,fontWeight=FontWeight.SemiBold)
                if(status.isNotEmpty() && (tab != 4 || (!syncing && status != wireless.status))) Text(status,style=MaterialTheme.typography.bodyMedium)
                when(tab){
                    0->{
                        Surface(
                            modifier = Modifier.fillMaxWidth(), shape = RoundedCornerShape(26.dp),
                            border = BorderStroke(1.dp, colors.primary.copy(alpha=.22f)),
                            color = colors.surface.copy(alpha=.54f)
                        ) {
                            Column(Modifier.background(Brush.linearGradient(listOf(
                                colors.primary.copy(alpha=.13f), colors.surface.copy(alpha=.2f))))
                                .padding(22.dp), verticalArrangement=Arrangement.spacedBy(12.dp)) {
                                Text("Open a file",style=MaterialTheme.typography.headlineMedium,
                                    fontWeight=FontWeight.SemiBold)
                                Text("Read a PDF, review slides or annotate a page.",
                                    style=MaterialTheme.typography.bodyMedium, color=colors.onSurfaceVariant)
                                Button(onClick={pick.launch(arrayOf("*/*"))},
                                    modifier=Modifier.fillMaxWidth().heightIn(min=48.dp)) { Text("Browse files") }
                                recent?.let { last ->
                                    OutlinedButton(onClick = {
                                        val target = Uri.parse(last)
                                        if (uri == target && pages > 0) {
                                            page = prefs.getInt("reader.page.$target", page).coerceIn(0, pages-1)
                                            pure = true
                                        }
                                        uri = target
                                        tab = 1
                                    }, modifier = Modifier.fillMaxWidth()) {
                                        Text("Continue · ${prefs.getString("recent.name","Document")} · ${prefs.getInt("reader.page.$last",0)+1}",
                                            maxLines=1, overflow=TextOverflow.Ellipsis)
                                    }
                                }
                            }
                        }
                        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                            GlassCard(Modifier.weight(1f), onClick = { route = PocketRoute.Scanner() }, padding = 14) {
                                Text("Scan", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                                Text("Camera · OCR · PDF", style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant)
                            }
                            GlassCard(Modifier.weight(1f), onClick = { route = PocketRoute.PdfStudio() }, padding = 14) {
                                Text("PDF Studio", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                                Text("Edit · sign · protect", style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant)
                            }
                        }
                        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                            GlassCard(Modifier.weight(1f), onClick = { route = PocketRoute.Files }, padding = 14) {
                                Text("Files", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                                Text("Offline library", style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant)
                            }
                            GlassCard(Modifier.weight(1f), onClick = { route = PocketRoute.Search }, padding = 14) {
                                Text("Search", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                                Text("Files · OCR · notes", style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant)
                            }
                        }
                        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                            GlassCard(Modifier.weight(1f), onClick = { route = PocketRoute.Docx() }, padding = 14) {
                                Text("Docs", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                                Text("DOCX editor", style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant)
                            }
                            GlassCard(Modifier.weight(1f), onClick = { route = PocketRoute.Sheets() }, padding = 14) {
                                Text("Sheets", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                                Text("XLSX · formulas", style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant)
                            }
                        }
                        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                            GlassCard(Modifier.weight(1f), onClick = { route = PocketRoute.Spaces() }, padding = 14) {
                                Text("Spaces 2.0", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                                Text("Visual canvas", style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant)
                            }
                            GlassCard(Modifier.weight(1f), onClick = { route = PocketRoute.ImageEditor() }, padding = 14) {
                                Text("Images", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                                Text("Crop · ink · export", style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant)
                            }
                        }
                        Row(Modifier.fillMaxWidth(),verticalAlignment=Alignment.CenterVertically) {
                            Text("Appearance", Modifier.weight(1f),style=MaterialTheme.typography.titleMedium)
                            Box {
                                TextButton(onClick={menu=true}){Text(names[style])}
                                DropdownMenu(menu,{menu=false}){names.forEachIndexed{i,n->
                                    DropdownMenuItem(text={Text(n)},onClick={theme(i);menu=false})}}
                            }
                        }
                        HorizontalDivider(color=colors.outline.copy(alpha=.22f))
                        Text("Incoming",style=MaterialTheme.typography.titleMedium)
                        if(items.isEmpty()) {
                            Text("Receive a file from a nearby computer. It stays on this device.",
                                style=MaterialTheme.typography.bodyMedium,color=colors.onSurfaceVariant)
                            OutlinedButton(onClick={tab=4}) { Text("Open Connect") }
                        }
                        if(items.isNotEmpty())OutlinedTextField(search,{search=it},label={Text("Search incoming files")})
                        items.filter{it.name.contains(search,true)}.forEach{f->TextButton(onClick={uri=Uri.fromFile(f);tab=1}){Text(f.name)}}
                    }
                    1->{
                        if (library.isNotEmpty()) {
                            Text("Paired library",style=MaterialTheme.typography.titleMedium)
                            OutlinedTextField(search,{search=it},label={Text("Find a synced file")})
                            var limit by remember(search) { mutableIntStateOf(24) }
                            val matches = library.filter { it.relativeTo(wireless.library).path.contains(search,true) }
                            matches.take(limit).forEach { file ->
                                TextButton(onClick={
                                    val next=Uri.fromFile(file)
                                    continuous=true
                                    if (uri==next && pages>0) {
                                        page=prefs.getInt("reader.page.$next",page).coerceIn(0,pages-1)
                                        pure=true
                                    }
                                    showLibrary=false;uri=next
                                }) { Text(file.relativeTo(wireless.library).path,maxLines=2,overflow=TextOverflow.Ellipsis) }
                            }
                            if (matches.size>limit) TextButton(onClick={limit+=24}) { Text("Show more") }
                        }
                        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            OutlinedButton(onClick={pick.launch(arrayOf("*/*"))}, modifier = Modifier.weight(1f)){Text("Choose file")}
                            OutlinedButton(onClick={route = PocketRoute.Files}, modifier = Modifier.weight(1f)){Text("File manager")}
                            IconButton(onClick={route = PocketRoute.Search}){Text("Find", fontSize = 11.sp, color = colors.primary)}
                        }
                        val u=uri
                        if(u!=null){
                            val ext = filename.substringAfterLast('.', "").lowercase()
                            Text(filename,style=MaterialTheme.typography.titleMedium)
                            ChipRow {
                                if (ext == "prismspace") ActionButton("Import Space copy") {
                                    work {
                                        val imported = SpaceBundle.unpack(applicationContext, u, filename)
                                        withContext(Dispatchers.Main) { route = PocketRoute.Spaces(board = imported.id) }
                                    }
                                }
                                if (ext == "pdf" || mime == "application/pdf") {
                                    ActionButton("Edit in PDF Studio", primary = true) {
                                        work {
                                            val bytes = cr.openInputStream(u)?.use { DocumentImaging.readBounded(it) }
                                                ?: error("File is unavailable")
                                            withContext(Dispatchers.Main) { route = PocketRoute.PdfStudio(bytes, filename) }
                                        }
                                    }
                                }
                                if (mime.startsWith("image/")) {
                                    ActionButton("Edit image", primary = true) { route = PocketRoute.ImageEditor(u) }
                                }
                                if (mime.startsWith("audio/") || mime.startsWith("video/")) {
                                    ActionButton("Open player", primary = true) { route = PocketRoute.Media(u) }
                                }
                                if (ext == "docx" || ext == "odt") {
                                    ActionButton("Edit in Docs", primary = true) { route = PocketRoute.Docx(u) }
                                }
                                if (ext == "xlsx" || ext == "ods" || ext == "csv") {
                                    ActionButton("Edit in Sheets", primary = true) { route = PocketRoute.Sheets(u) }
                                }
                            }
                            if(pages>0) Row(verticalAlignment=Alignment.CenterVertically) {
                                Text(if(continuous) "Continuous reading" else "Single page", Modifier.weight(1f), style=MaterialTheme.typography.labelLarge)
                                TextButton(onClick={continuous=!continuous}) { Text(if(continuous) "Single page" else "Continuous") }
                            }
                            if(pages>0)Row{TextButton(enabled=page>0,onClick={page--}){Text("Previous")};Text("${page+1} / $pages");TextButton(enabled=page+1<pages,onClick={page++}){Text("Next")}}
                            if(bitmap!=null) OutlinedButton(onClick={pure=true}){Text("Pure • tap for controls")}
                            bitmap?.let{Image(it.asImageBitmap(),filename,Modifier.fillMaxWidth().aspectRatio(it.width.toFloat()/it.height))}
                            if(mime.startsWith("audio/")||mime.startsWith("video/"))key(u){
                                AndroidView(factory={ctx->VideoView(ctx).apply{setVideoURI(u);setMediaController(MediaController(ctx));setOnPreparedListener{seekTo(1)}}},modifier=Modifier.fillMaxWidth().height(260.dp))
                            }
                            if(edit){OutlinedTextField(body,{body=it},modifier=Modifier.fillMaxWidth(),maxLines=18);Button(onClick={save.launch("copy-$filename")}){Text("Save text copy")}}else if(body.isNotEmpty())Text(body)
                            OutlinedButton(onClick={export.launch(filename)}){Text("Export original")}
                            if(u.scheme=="content")TextButton(onClick={
                                val share=Intent(Intent.ACTION_SEND).apply{type=mime.ifBlank{"*/*"};putExtra(Intent.EXTRA_STREAM,u);addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)}
                                startActivity(Intent.createChooser(share,"Share with"))
                            }){Text("Share")}
                        }
                    }
                    2->{
                        GlassCard(Modifier.fillMaxWidth(), onClick = { route = PocketRoute.Spaces() }, padding = 14) {
                            Text("Open Spaces 2.0 Canvas", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                            Text("Infinite visual boards for PDFs, scans, notes and files.", style = MaterialTheme.typography.bodySmall, color = colors.onSurfaceVariant)
                        }
                        Notebook(prefs);Sketch(prefs)
                    }
                    3->{
                        GlassCard(Modifier.fillMaxWidth(), onClick = { route = PocketRoute.Scanner() }, padding = 14) {
                            Text("Document Scanner", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                            Text("Camera2 capture, perspective warp, filters, offline OCR and searchable PDF.", style = MaterialTheme.typography.bodySmall, color = colors.onSurfaceVariant)
                        }
                        GlassCard(Modifier.fillMaxWidth(), onClick = { route = PocketRoute.PdfStudio() }, padding = 14) {
                            Text("PDF Studio Pro", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                            Text("Reorder, rotate, crop, merge, watermark, annotate, sign, redact and encrypt.", style = MaterialTheme.typography.bodySmall, color = colors.onSurfaceVariant)
                        }
                        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                            GlassCard(Modifier.weight(1f), onClick = { route = PocketRoute.ImageEditor() }, padding = 14) {
                                Text("Image Editor", style = MaterialTheme.typography.titleSmall, fontWeight = FontWeight.SemiBold)
                                Text("Crop · filters · ink", style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant)
                            }
                            GlassCard(Modifier.weight(1f), onClick = { route = PocketRoute.Media() }, padding = 14) {
                                Text("Media Player", style = MaterialTheme.typography.titleSmall, fontWeight = FontWeight.SemiBold)
                                Text("Audio · video queue", style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant)
                            }
                        }
                        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                            GlassCard(Modifier.weight(1f), onClick = { route = PocketRoute.Docx() }, padding = 14) {
                                Text("PRISM Docs", style = MaterialTheme.typography.titleSmall, fontWeight = FontWeight.SemiBold)
                                Text("Native DOCX", style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant)
                            }
                            GlassCard(Modifier.weight(1f), onClick = { route = PocketRoute.Sheets() }, padding = 14) {
                                Text("PRISM Sheets", style = MaterialTheme.typography.titleSmall, fontWeight = FontWeight.SemiBold)
                                Text("XLSX · formulas", style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant)
                            }
                        }
                        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                            GlassCard(Modifier.weight(1f), onClick = { route = PocketRoute.Files }, padding = 14) {
                                Text("File Manager", style = MaterialTheme.typography.titleSmall, fontWeight = FontWeight.SemiBold)
                                Text("Library & incoming", style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant)
                            }
                            GlassCard(Modifier.weight(1f), onClick = { route = PocketRoute.Search }, padding = 14) {
                                Text("Universal Search", style = MaterialTheme.typography.titleSmall, fontWeight = FontWeight.SemiBold)
                                Text("Files · OCR · Spaces", style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant)
                            }
                        }
                        HorizontalDivider(color=colors.outline.copy(alpha=.22f))
                        Text("Images to PDF", style = MaterialTheme.typography.titleMedium)
                        Button(onClick={select.launch(arrayOf("image/*"))}){Text("Select images • up to 24")}
                        if(images.isNotEmpty())OutlinedButton(onClick={pdf.launch("Prism.pdf")}){Text(if (images.size == 1) "Export 1 page" else "Export ${images.size} pages")}
                    }
                    4->{
                        val fields = invitation.split('|')
                        val direct = fields.size == 5 && fields[0] in listOf("PR1", "PR2", "PR2W")
                        val sending = direct && fields.last() == "R"
                        val receiving = direct && fields.last() == "S"
                        if (paired) {
                            Surface(shape = RoundedCornerShape(16.dp), color = colors.surfaceVariant) {
                                Column(Modifier.fillMaxWidth().padding(12.dp)) {
                                    Text("Paired desktop · ${wireless.code.take(8)}", fontWeight = FontWeight.SemiBold)
                                    Text(if (syncing) "Syncing $progress" else wireless.status)
                                    if (syncing) LinearProgressIndicator(Modifier.fillMaxWidth())
                                    if (!wireless.scheduled) Text("Auto sync unavailable", color = colors.error)
                                    Row {
                                        if (syncing) TextButton(onClick = { cancelSync?.set(true) }) { Text("Cancel") }
                                        else {
                                            Button(enabled = active == null, onClick = { cycle++ }) {
                                                Text(if (wireless.status.startsWith("Offline")) "Retry" else "Sync now")
                                            }
                                            TextButton(onClick = {
                                                syncing = true
                                                scope.launch {
                                                    try {
                                                        withContext(Dispatchers.IO) { wireless.forget() }
                                                        status = "Disconnected"
                                                    } catch (e: Exception) { status = "Check folder access" }
                                                    finally {
                                                        paired = wireless.code.isNotEmpty()
                                                        if (!paired) { showLibrary = false; library = emptyList() }
                                                        syncing = false
                                                    }
                                                }
                                            }) { Text("Disconnect") }
                                        }
                                    }
                                }
                            }
                        } else if (!direct) Text("No paired desktop", color = colors.onSurfaceVariant)
                        var nearby by remember { mutableStateOf("") }
                        LaunchedEffect(Unit) {
                            withContext(Dispatchers.IO) {
                                runCatching {
                                    java.net.DatagramSocket(48731).use { socket ->
                                        socket.soTimeout=1500
                                        var last=0L
                                        while(isActive) {
                                            val packet=java.net.DatagramPacket(ByteArray(80),80)
                                            try {
                                                socket.receive(packet)
                                                val hint=String(packet.data,0,packet.length)
                                                if (packet.address.isSiteLocalAddress && hint.matches(Regex("PRISM-NEARBY/1 [a-f0-9]{12}"))) {
                                                    nearby="Nearby · ${packet.address.hostAddress} · scan its private QR"
                                                    last=System.nanoTime()
                                                }
                                            } catch (_:java.net.SocketTimeoutException) {
                                                if(System.nanoTime()-last>6000000000L) nearby=""
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        if(nearby.isNotEmpty()) Text(nearby,color=colors.primary)
                        if (active == null) {
                            Row(verticalAlignment = Alignment.CenterVertically) {
                                Button(onClick = { scanningQr = true }) { Text("Scan QR") }
                                TextButton(onClick = { manual = !manual }) { Text("Enter code") }
                                if (invitation.isNotEmpty()) TextButton(onClick = { acceptCode("") }) { Text("Clear") }
                            }
                            if (manual) OutlinedTextField(invitation, ::acceptCode, label = { Text("Desktop code") },
                                modifier = Modifier.fillMaxWidth(), singleLine = true,
                                visualTransformation = androidx.compose.ui.text.input.PasswordVisualTransformation())
                            if (invitation.startsWith("PS3|")) {
                                if (paired) Text("Disconnect first to pair another desktop")
                                else Button(enabled = !syncing, onClick = {
                                    syncing = true
                                    val code = invitation
                                    scope.launch {
                                        try {
                                            withContext(Dispatchers.IO) { wireless.pair(code) }
                                            invitation = ""
                                            manual = false
                                            paired = true
                                        } catch (e: Exception) { status = "Check the desktop code" }
                                        finally { syncing = false }
                                    }
                                }) { Text("Pair & sync") }
                            } else if (sending || receiving) {
                                Text("Desktop · ${fields[1].substringBefore(':')}", fontWeight = FontWeight.SemiBold)
                            } else if (invitation.isNotEmpty()) Text("Enter the full desktop code")
                        }
                        if (invitation.trim().startsWith("PR2W|")) Row(verticalAlignment=Alignment.CenterVertically) {
                            Checkbox(internetAllowed,{internetAllowed=it},enabled=active==null)
                            Text("Allow Internet transfer to "+invitation.trim().split('|').getOrNull(1))
                        }
                        if (active == null && sending) {
                            Button(onClick = { chooseOutgoing.launch(arrayOf("*/*")) }) { Text("Choose file") }
                            val doc = uri
                            val slides = deck
                            val count = pages
                            if (doc!=null && count>0) {
                                fun frame(n:Int) = slides?.render(n,1700) ?: render(doc,n).first
                                Row {
                                    TextButton(onClick={
                                        val pos = prefs.getInt("reader.page.$doc", page).coerceIn(0,count-1)
                                        sendPrepared {
                                            val hash=cr.identity(doc)
                                            val packet=readingPacket(prefs,doc,hash,pos,frame(pos))
                                            File(cacheDir,"PRISM-$hash-${System.currentTimeMillis()}.prismread").apply { writeBytes(packet) }
                                        }
                                    }) { Text("Send page & ink") }
                                    TextButton(onClick={
                                        work {
                                            val restored=restorePacket(prefs,doc,cr.identity(doc),incoming,count,::frame)
                                            withContext(Dispatchers.Main) {
                                                if (uri==doc) {
                                                    page=restored.first
                                                    tab=1
                                                    pure=true
                                                    if (restored.second) Toast.makeText(this@Pocket,"Local ink kept. Other copy in Incoming.",Toast.LENGTH_LONG).show()
                                                }
                                            }
                                        }
                                    }) { Text("Continue") }
                                }
                            }
                            Row(Modifier.horizontalScroll(rememberScrollState())) {
                                TextButton(onClick={chooseBatch.launch(arrayOf("*/*"))}) { Text("Pick files") }
                                TextButton(onClick={chooseTree.launch(null)}) { Text("Pick folder") }
                                TextButton(onClick={
                                    val text=getSystemService(ClipboardManager::class.java).primaryClip?.getItemAt(0)?.text?.toString()
                                    val bytes=text?.toByteArray()
                                    if (bytes==null || bytes.size !in 1..65536) status="Copy up to 64 KiB of plain text first"
                                    else sendPrepared { File(cacheDir,"Clipboard-${System.currentTimeMillis()}.txt").apply { writeBytes(bytes) } }
                                }) { Text("Send clipboard") }
                            }
                            if (bundleTree!=null || bundleFiles.isNotEmpty()) {
                                Text("ZIP · skips hidden entries · 2 GiB maximum")
                                Button(onClick={
                                    val files=bundleFiles
                                    val tree=bundleTree
                                    sendPrepared {
                                        val zip=File(cacheDir,"PRISM-${System.currentTimeMillis()}.zip")
                                        try { cr.bundle(zip,files,tree); zip }
                                        catch(e:Exception) { zip.delete(); throw e }
                                    }
                                }) { Text(if (bundleTree!=null) "Send selected folder" else "Send ${bundleFiles.size} files") }
                            }
                        }
                        if (active==null && receiving) TextButton(onClick={
                            receiveChoices = SpacesStore(this@Pocket).boards()
                        }) { Text(receiveBoard?.let { "Receive into Incoming + ${it.name}" } ?: "Receive into Incoming") }
                        receiveChoices?.let { choices ->
                            AlertDialog(onDismissRequest={receiveChoices=null}, title={Text("Link received file to a Space")},
                                text={Column(Modifier.verticalScroll(rememberScrollState())) {
                                    choices.forEach { b -> TextButton(onClick={receiveBoard=b;receiveChoices=null}) {Text(b.name)} }
                                }},
                                confirmButton={TextButton(onClick={receiveBoard=null;receiveChoices=null}) {Text("Incoming only")}})
                        }
                        if(active!=null)Button(onClick={active?.cancel()}){Text("Cancel")}
                        else if (sending || receiving) {
                            val send = sending
                            val u = outgoing ?: uri
                            Button(enabled=!send||u!=null,onClick={
                                val code=invitation;val link=Direct(internetAllowed);active=link;status="Connecting…"
                                work{
                                    try{
                                        val (n,size)=if(send)info(u!!)else "" to 0L
                                        val received=link.join(code,incoming,send,n,size,{cr.openInputStream(u!!)!!}){status=it}
                                        items=incoming.listFiles()?.filter{!it.name.endsWith(".part")}.orEmpty()
                                        val board=receiveBoard
                                        status=if (received!=null && board!=null && !send) {
                                            runCatching {
                                                SpacesStore(this@Pocket).addFile(board.id,Uri.fromFile(received),received.name)
                                                "Verified • linked to ${board.name}"
                                            }.getOrElse { "Verified • saved in Incoming, could not add Space link" }
                                        } else "Transfer verified"
                                        invitation=""
                                    } catch (e: Exception) {
                                        status = when {
                                            link.cancelled -> "Transfer cancelled"
                                            e is java.nio.file.FileAlreadyExistsException -> "Already received. Existing file kept."
                                            e is java.net.SocketTimeoutException -> "Connection timed out. Create a new invitation."
                                            e is IllegalArgumentException -> "Check invitation and direction."
                                            e is javax.net.ssl.SSLException -> "Could not verify the connection."
                                            else -> "Transfer interrupted. Check Wi-Fi, access and storage."
                                        }
                                    } finally {
                                        active = null
                                    }
                                }
                            }){Text(if(send) if(u==null) "Select a file" else "Send ${if (outgoing != null) outgoingName else filename}" else "Receive file")}
                        }
                        if (active == null) {
                            Row {
                                TextButton(enabled = !syncing, onClick = { syncOptions = true }) { Text("Sync settings") }
                                TextButton(onClick = { route = PocketRoute.Transfers }) { Text("History") }
                                TextButton(onClick = { help = !help }) { Text(if (help) "Less" else "Help") }
                            }
                            if (help) {
                                Text("On the same Wi-Fi, open PRISM Sync. Choose Wireless for library sync or Send / Receive for a single transfer. Compare the six digits before approving.")
                                if (paired) {
                                    Text("Folder sync can replace originals. Previous versions are in History.")
                                    OutlinedButton(enabled = !syncing, onClick = { chooseSync.launch(null) }) { Text("Select phone folder") }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
