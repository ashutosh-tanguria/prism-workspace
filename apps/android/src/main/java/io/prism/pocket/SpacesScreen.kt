package io.prism.pocket

import android.net.Uri
import androidx.compose.ui.graphics.nativeCanvas
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.unit.IntSize
import kotlinx.coroutines.*
import org.json.JSONObject
import org.json.JSONArray
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts.OpenDocument
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.gestures.detectTransformGestures
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlin.math.max

@Composable
internal fun SpacesScreen(
    initialBoard: String? = null,
    initialCard: String? = null,
    onBack: () -> Unit,
    onOpenUri: (Uri, Int) -> Unit,
    onOpenScan: (String) -> Unit
) {
    val context = LocalContext.current
    val store = remember { SpacesStore(context) }
    var boards by remember { mutableStateOf(store.boards()) }
    var boardId by remember { mutableStateOf(initialBoard ?: boards.first().id) }
    val board = boards.firstOrNull { it.id == boardId } ?: boards.first()
    var message by remember { mutableStateOf("") }
    var selectedId by remember { mutableStateOf<String?>(null) }
    var showNewNote by remember { mutableStateOf(false) }
    var noteTitle by remember { mutableStateOf("") }
    var noteBody by remember { mutableStateOf("") }
    var showBoards by remember { mutableStateOf(false) }
    var newBoardName by remember { mutableStateOf("") }
    var focus by remember { mutableStateOf<SpaceCard?>(null) }
    val viewport = remember(boardId) { Viewport() }
    var editing by remember { mutableStateOf<SpaceCard?>(null) }
    var relink by remember { mutableStateOf<SpaceCard?>(null) }
    var pageCard by remember { mutableStateOf<SpaceCard?>(null) }
    var pageText by remember { mutableStateOf("") }
    var sectionCard by remember(boardId) { mutableStateOf<SpaceCard?>(null) }
    var moveSection by remember(boardId) { mutableStateOf(false) }
    var snap by remember { mutableStateOf(false) }
    var dragging by remember { mutableStateOf<SpaceCard?>(null) }

    LaunchedEffect(initialCard) {
        if (initialCard != null) {
            val owner = boards.find { b -> b.cards.any { it.id == initialCard } }
            if (owner != null) {
                boardId = owner.id
                selectedId = initialCard
                focus = owner.cards.first { it.id == initialCard }
            } else message = "This card is no longer available"
        }
    }

    fun reload() {
        boards = store.boards()
        if (boards.none { it.id == boardId }) boardId = boards.first().id
    }

    val pickFile = rememberLauncherForActivityResult(OpenDocument()) { uri ->
        if (uri != null) {
            val name = runCatching {
                context.contentResolver.query(uri, arrayOf(android.provider.OpenableColumns.DISPLAY_NAME),
                    null, null, null)?.use { c -> if (c.moveToFirst()) c.getString(0) else null }
            }.getOrNull() ?: "File"
            val old = relink
            relink = null
            val retained = runCatching {
                context.contentResolver.takePersistableUriPermission(uri, android.content.Intent.FLAG_GRANT_READ_URI_PERMISSION)
            }.isSuccess
            if (old == null) store.addFile(boardId, uri, name)
            else store.updateCard(boardId, old.copy(reference = uri.toString(), title = name))
            reload()
            message = if (retained) "Linked $name" else "Temporary link. Reconnect if permission expires."
        }
    }

    val scope = rememberCoroutineScope()
    var busy by remember { mutableStateOf(false) }
    var drawing by remember(boardId) { mutableStateOf(false) }
    var connector by remember(boardId) { mutableStateOf<CardLink?>(null) }
    var linking by remember(boardId) { mutableStateOf<String?>(null) }
    var area by remember { mutableStateOf(IntSize.Zero) }
    val stroke = remember(boardId) { mutableStateListOf<Offset>() }
    fun fit() {
        if (area.width == 0 || area.height == 0) return
        val points = board.cards.flatMap {
            listOf(Offset(it.x*140,it.y*110),Offset((it.x+it.width)*140,(it.y+it.height)*110))
        }.toMutableList()
        board.ink.forEach { ink ->
            val origin = ink.origin()
            val a = ink.getJSONArray("prismInk")
            for (i in 0 until a.length() step 2) points.add(origin + a.point(i))
        }
        if (points.isEmpty()) return
        val min = Offset(points.minOf { it.x },points.minOf { it.y })
        val max = Offset(points.maxOf { it.x },points.maxOf { it.y })
        val size = Offset(area.width.toFloat(),area.height.toFloat())
        viewport.scale = (.85f * minOf(size.x/(max.x-min.x),size.y/(max.y-min.y))).coerceIn(.05f,4f)
        viewport.offset = (size - (min+max)*viewport.scale)/2f
    }
    LaunchedEffect(boardId, area) { fit() }
    fun exchange(operation: suspend () -> Unit) {
        if (busy) return
        busy = true
        scope.launch {
            try { operation() }
            catch (e: CancellationException) { throw e }
            catch (e: Exception) { message = e.message ?: "Space exchange failed" }
            finally { busy = false }
        }
    }
    val importSpace = rememberLauncherForActivityResult(OpenDocument()) { uri ->
        if (uri != null) exchange {
            val imported = withContext(Dispatchers.IO) {
                SpaceBundle.unpack(context,uri,uri.lastPathSegment?.substringAfterLast('/') ?: "Imported")
            }
            reload()
            boardId = imported.id
            selectedId = null
            message = "Imported a local copy"
        }
    }
    fun export(send: Boolean) = exchange {
        message = "Preparing Space with linked files…"
        val file = withContext(Dispatchers.IO) { SpaceBundle.pack(context,board) }
        if (send) {
            message = withContext(Dispatchers.IO) {
                val wireless = Wireless(context)
                try { wireless.queueCopy(file) } finally { file.delete() }
                runCatching { wireless.run() }.getOrElse { "Queued for Connect • ${it.message}" }
            }
        } else {
            val uri = androidx.core.content.FileProvider.getUriForFile(context,context.packageName+".files",file)
            launchShare(context,uri,"application/zip")
            message = ""
        }
    }
    BackHandler { if (drawing || linking != null) { drawing = false; linking = null } else onBack() }

    ToolScreen("Spaces", "${board.name} · ${board.cards.size} cards", onBack, actions = {
        TextButton(enabled = !busy,onClick = { importSpace.launch(arrayOf("*/*")) }) { Text("Import") }
        TextButton(enabled = !busy,onClick = { export(false) }) { Text("Share with files") }
        TextButton(enabled = !busy,onClick = { export(true) }) { Text("Send with files") }
        TextButton(onClick = { showBoards = !showBoards }) { Text("Boards") }
        TextButton(onClick = { editing = null; noteTitle = ""; noteBody = ""; showNewNote = true }) { Text("+ Note") }
        TextButton(onClick = { relink = null; pickFile.launch(arrayOf("*/*")) }) { Text("+ File") }
    }) {
        MessageBanner(message) { message = "" }
        if (showBoards) {
            GlassCard(Modifier.fillMaxWidth().padding(12.dp)) {
                Text("Spaces", style = MaterialTheme.typography.titleMedium)
                Row(Modifier.horizontalScroll(rememberScrollState())) {
                    TextButton(onClick={
                        message=runCatching { store.saveSnapshot(boardId); "Snapshot saved • linked files stay in place" }
                            .getOrElse { it.message ?: "Save failed" }
                    }) { Text("Save / replace snapshot") }
                    TextButton(onClick={
                        message=runCatching {
                            boardId=store.restoreSnapshot(boardId).id
                            selectedId=null
                            reload()
                            showBoards=false
                            "Recovered as a separate board"
                        }.getOrElse { it.message ?: "Recovery failed" }
                    }) { Text("Recover copy") }
                }
                Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
                    horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    boards.forEach { b ->
                        SmallChip(b.name, b.id == boardId) { boardId = b.id; showBoards = false; selectedId = null }
                    }
                }
                Row(verticalAlignment = Alignment.CenterVertically) {
                    OutlinedTextField(newBoardName, { newBoardName = it.take(80) },
                        Modifier.weight(1f), label = { Text("New space name") }, singleLine = true)
                    TextButton(enabled = newBoardName.isNotBlank(), onClick = {
                        val created = store.createBoard(newBoardName)
                        newBoardName = ""
                        boardId = created.id
                        showBoards = false
                        reload()
                    }) { Text("Create") }
                }
            }
        }
        val colors = MaterialTheme.colorScheme
        Box(Modifier.fillMaxWidth().weight(1f).clipToBounds().onSizeChanged { area = it }) {
            Canvas(Modifier.fillMaxSize().pointerInput(boardId,drawing) {
                fun world(position: Offset) = (position - viewport.offset)/viewport.scale
                if (drawing) detectDragGestures(
                    onDragStart = { stroke.clear(); stroke.add(world(it)) },
                    onDragCancel = { stroke.clear() },
                    onDragEnd = {
                        if (stroke.size >= 2) {
                            val start = stroke.first()
                            val points = JSONArray()
                            stroke.forEach { points.put(it.x-start.x).put(it.y-start.y) }
                            val item = JSONObject().put("type","text").put("text","").put("width",1).put("height",1)
                                .put("id",java.util.UUID.randomUUID().toString()).put("prismInk",points)
                                .put("x",start.x).put("y",start.y)
                            store.editBoard(boardId) { it.copy(ink=it.ink+item) }
                            reload()
                        }
                        stroke.clear()
                    }) { change,_ ->
                        change.consume()
                        if (stroke.size < 32768) stroke.add(world(change.position))
                    }
                else
                detectTransformGestures { centroid, pan, zoom, _ ->
                    val next = (viewport.scale * zoom).coerceIn(.05f, 4f)
                    viewport.offset = centroid - (centroid - viewport.offset) * (next / viewport.scale) + pan
                    viewport.scale = next
                }
            }) {
                drawRect(colors.background)
                val grid = 35f * viewport.scale
                var x = (viewport.offset.x % grid + grid) % grid
                while (x < size.width) {
                    var y = (viewport.offset.y % grid + grid) % grid
                    while (y < size.height) {
                        drawCircle(colors.primary.copy(alpha = .18f), 1.5f, Offset(x, y))
                        y += grid
                    }
                    x += grid
                }
                fun screen(o: Offset) = o*viewport.scale + viewport.offset
                val cards = board.cards.associate { card ->
                    val c = dragging?.takeIf { it.id == card.id } ?: card
                    c.id to c
                }
                fun SpaceCard.center() = screen(Offset((x+width/2)*140,(y+height/2)*110))
                val paint = android.text.TextPaint(android.graphics.Paint.ANTI_ALIAS_FLAG).apply {
                    color = colors.onSurface.toArgb()
                    textSize = 13.sp.toPx()
                    textAlign = android.graphics.Paint.Align.CENTER
                }
                cards.values.filter { it.groupId.isNotBlank() }.groupBy { it.groupId }.forEach { (name,members) ->
                    val top=screen(Offset(members.minOf { it.x }*140-14,members.minOf { it.y }*110-44))
                    val end=screen(Offset(members.maxOf { it.x+it.width }*140+14,members.maxOf { it.y+it.height }*110+14))
                    val bounds=Size(end.x-top.x,end.y-top.y)
                    drawRect(colors.primary.copy(alpha=.08f),top,bounds)
                    drawRect(colors.primary,top,bounds,style=Stroke(1.dp.toPx()))
                    if (bounds.width>32 && viewport.scale>.4f) {
                        val text=android.text.TextUtils.ellipsize(name,paint,bounds.width-12,android.text.TextUtils.TruncateAt.END)
                        drawContext.canvas.nativeCanvas.drawText(text.toString(),(top.x+end.x)/2,top.y+28*viewport.scale,paint)
                    }
                }
                board.links.forEach { edge ->
                    val from = cards[edge.from] ?: return@forEach
                    val to = cards[edge.to] ?: return@forEach
                    val delta = to.center()-from.center()
                    val axis = if (kotlin.math.abs(delta.x)>kotlin.math.abs(delta.y))
                        Offset(kotlin.math.sign(delta.x),0f) else Offset(0f,kotlin.math.sign(delta.y))
                    val normal = Offset(-axis.y,axis.x)
                    fun SpaceCard.radius() = (if (axis.x == 0f) height*55 else width*70)*viewport.scale
                    val a = from.center()+axis*from.radius()
                    val b = to.center()-axis*to.radius()
                    val bend = axis*((b-a).getDistance()*.45f).coerceIn(12f,260f)
                    val shift = if (board.links.any { it.from==edge.to && it.to==edge.from }) normal*24.dp.toPx() else Offset.Zero
                    val c = a+bend+shift
                    val d = b-bend+shift
                    drawPath(Path().apply {
                        moveTo(a.x,a.y)
                        cubicTo(c.x,c.y,d.x,d.y,b.x,b.y)
                    }, colors.primary, style=Stroke(2.dp.toPx()))
                    for (side in listOf(-1f,1f))
                        drawLine(colors.primary,b,b-axis*10.dp.toPx()+normal*(side*5.dp.toPx()),2.dp.toPx())
                    if (edge.label.isNotEmpty()) {
                        val mid = (a+b)*.5f+shift*.75f
                        val caption = android.text.TextUtils.ellipsize(edge.label,paint,150.dp.toPx(),
                            android.text.TextUtils.TruncateAt.END).toString()
                        val w = paint.measureText(caption)/2+4.dp.toPx()
                        val h = paint.textSize*.8f
                        drawRect(colors.surface,mid-Offset(w,h),Size(2*w,2*h))
                        drawContext.canvas.nativeCanvas.drawText(caption,mid.x,mid.y-(paint.ascent()+paint.descent())/2,paint)
                    }
                }
                board.ink.forEach { ink ->
                    val origin = ink.origin()
                    val a = ink.getJSONArray("prismInk")
                    val marker = ink.optInt("marker") != 0
                    for (i in 2 until a.length() step 2) {
                        drawLine(colors.primary.copy(alpha=if (marker) .45f else 1f),
                            screen(origin+a.point(i-2)),screen(origin+a.point(i)),viewport.scale*if (marker) 16 else 3)
                    }
                }
                for (i in 1 until stroke.size) drawLine(colors.primary,screen(stroke[i-1]),screen(stroke[i]),3*viewport.scale)
            }
            for (stored in board.cards) key(stored.id) {
                val card = dragging?.takeIf { it.id == stored.id } ?: stored
                val cardColor = Color(card.color)
                val width = with(androidx.compose.ui.platform.LocalDensity.current) { (card.width * 140 * viewport.scale).toDp() }
                val height = with(androidx.compose.ui.platform.LocalDensity.current) { (card.height * 110 * viewport.scale).toDp() }
                val x = with(androidx.compose.ui.platform.LocalDensity.current) { (card.x * 140 * viewport.scale + viewport.offset.x).toDp() }
                val y = with(androidx.compose.ui.platform.LocalDensity.current) { (card.y * 110 * viewport.scale + viewport.offset.y).toDp() }
                val selected = card.id == selectedId
                Column(Modifier.offset(x, y).size(width.coerceAtLeast(86.dp), height.coerceAtLeast(60.dp))
                    .clip(RoundedCornerShape(18.dp))
                    .background(Color(0xFF1B1B20).copy(alpha = .92f))
                    .border(if (selected) 2.dp else 1.dp,
                        if (selected) colors.primary else cardColor.copy(alpha = .55f), RoundedCornerShape(18.dp))
                    .pointerInput(stored, boardId, snap, moveSection) {
                        detectDragGestures(
                            onDragStart = { selectedId = stored.id; dragging = stored },
                            onDragCancel = { dragging = null },
                            onDragEnd = {
                                val moved = dragging
                                dragging = null
                                if (moved != null && !moved.locked) {
                                    val final = if (!snap) moved else moved.copy(
                                        x = kotlin.math.round(moved.x * 4) / 4,
                                        y = kotlin.math.round(moved.y * 110 / 35) * 35 / 110)
                                    if (moveSection && stored.groupId.isNotEmpty()) {
                                        store.editBoard(boardId) { current ->
                                            current.copy(cards=current.cards.map { member ->
                                                if (!member.locked && (member.groupId==stored.groupId ||
                                                        member.groupId.startsWith(stored.groupId+"/")))
                                                    member.copy(x=member.x+(final.x-stored.x),y=member.y+(final.y-stored.y),
                                                        updatedAt=System.currentTimeMillis())
                                                else member
                                            })
                                        }
                                    } else store.updateCard(boardId, final)
                                    reload()
                                }
                            }
                        ) { change, delta ->
                            change.consume()
                            val previous = dragging ?: stored
                            if (!previous.locked) dragging = previous.copy(
                                x = previous.x + delta.x / (140f * viewport.scale),
                                y = previous.y + delta.y / (110f * viewport.scale))
                        }
                    }
                    .clickable {
                        val from = linking
                        if (from != null) {
                            linking = null
                            if (from != card.id) {
                                connector = board.links.find { it.from == from && it.to == card.id }
                                    ?: CardLink(from,card.id)
                            }
                        } else if (selectedId == card.id) focus = card else selectedId = card.id
                    }.padding(10.dp)) {
                    Text(when (card.kind) {
                        SpaceCardKind.NOTE -> "Note"
                        SpaceCardKind.FILE -> "File"
                        SpaceCardKind.SCAN -> "Scan"
                        SpaceCardKind.IMAGE -> "Image"
                        SpaceCardKind.FOLDER -> "Folder"
                        SpaceCardKind.SPACE -> "Space"
                        SpaceCardKind.LINK -> "Link"
                    }, color = cardColor, fontSize = 10.sp, fontWeight = FontWeight.Bold)
                    Text(card.title, color = Color.White, fontSize = 12.sp, fontWeight = FontWeight.SemiBold,
                        maxLines = 2, overflow = TextOverflow.Ellipsis)
                    if (card.subtitle.isNotBlank()) Text(card.subtitle, color = Color.White.copy(alpha = .72f),
                        fontSize = 9.sp, maxLines = 2, overflow = TextOverflow.Ellipsis)
                    if (card.locked) Text("Locked", color = Color.White.copy(alpha = .55f), fontSize = 8.sp)
                }
            }
        }
        val chosen = board.cards.firstOrNull { it.id == selectedId }
        Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()).padding(horizontal = 12.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
            SmallChip("Draw", drawing) { drawing = !drawing; linking = null; stroke.clear() }
            if (board.ink.isNotEmpty()) ActionButton("Undo stroke") {
                store.editBoard(boardId) { it.copy(ink=it.ink.dropLast(1)) }
                reload()
            }
            ActionButton("Fit") { fit() }
            if (chosen != null) SmallChip(if (linking == null) "Connect" else "Tap target to edit", linking != null) {
                linking = if (linking == null) chosen.id else null
                drawing = false
            }
            SmallChip("Snap", snap) { snap = !snap }
            ActionButton("Home") { viewport.scale = 1f; viewport.offset = Offset.Zero }
            if (chosen != null) {
                if (chosen.kind == SpaceCardKind.FILE || chosen.kind == SpaceCardKind.IMAGE) {
                    ActionButton("Relink") { relink = chosen; pickFile.launch(arrayOf("*/*")) }
                    ActionButton("Page / slide") { pageText = (chosen.page + 1).toString(); pageCard = chosen }
                }
                ActionButton("Open") { focus = chosen }
                ActionButton("Section") { sectionCard=chosen }
                if (chosen.groupId.isNotBlank()) SmallChip("Move section",moveSection) { moveSection=!moveSection }
                ActionButton(if (chosen.locked) "Unlock" else "Lock") {
                    store.updateCard(boardId, chosen.copy(locked = !chosen.locked)); reload()
                }
                if (!chosen.locked) ActionButton("Smaller") {
                    store.updateCard(boardId, chosen.copy(width = max(.6f, chosen.width - .3f), height = max(.5f, chosen.height - .2f)))
                    reload()
                }
                if (!chosen.locked) ActionButton("Larger") {
                    store.updateCard(boardId, chosen.copy(width = (chosen.width + .3f).coerceAtMost(6f), height = (chosen.height + .2f).coerceAtMost(4f)))
                    reload()
                }
                ActionButton("Nested space") {
                    val created = store.createBoard("${chosen.title} space", boardId)
                    store.addCard(boardId, SpaceCard(java.util.UUID.randomUUID().toString(),
                        SpaceCardKind.SPACE, created.name, "Nested", created.id, color = 0xFF9C6B4A.toInt()))
                    reload()
                    message = "Created nested space"
                }
                ActionButton("Delete") {
                    store.removeCard(boardId, chosen.id); selectedId = null; reload()
                }
            } else {
                Text("Pinch to zoom · drag cards · tap twice to open", style = MaterialTheme.typography.labelSmall,
                    color = colors.onSurfaceVariant)
            }
        }
        sectionCard?.let { card ->
            var path by remember(card) { mutableStateOf(card.groupId) }
            AlertDialog(onDismissRequest={sectionCard=null},title={Text("Section path")},
                text={OutlinedTextField(path,{path=it},singleLine=true,label={Text("Course/Week or blank to remove")})},
                confirmButton={TextButton(onClick={
                    store.updateCard(boardId,card.copy(groupId=path.trim()))
                    sectionCard=null
                    reload()
                }) {Text("Save")}},
                dismissButton={TextButton(onClick={sectionCard=null}) {Text("Cancel")}})
        }
        connector?.let { edge ->
            var label by remember(edge) { mutableStateOf(edge.label) }
            val existing = edge in board.links
            fun applyLink(remove: Boolean) {
                runCatching {
                    store.editBoard(boardId) { current ->
                        val i = current.links.indexOf(edge)
                        val links = current.links.toMutableList()
                        require(current.cards.any { it.id == edge.from } && current.cards.any { it.id == edge.to })
                        if (existing) {
                            require(i >= 0) { "Connector changed" }
                            if (remove) links.removeAt(i) else links[i] = edge.copy(label=label)
                        } else {
                            require(links.none { it.from == edge.from && it.to == edge.to })
                            links.add(edge.copy(label=label))
                        }
                        current.copy(links=links)
                    }
                    connector = null
                    reload()
                }.onFailure { message = it.message ?: "Could not save connector" }
            }
            AlertDialog(onDismissRequest = { connector = null }, title = { Text("Directed connector") },
                text = { OutlinedTextField(label, { label = it }, singleLine=true, label={ Text("Label") }) },
                confirmButton = { TextButton(onClick={ applyLink(false) }) { Text("Save") } },
                dismissButton = { Row {
                    if (existing) TextButton(onClick={ applyLink(true) }) { Text("Remove") }
                    TextButton(onClick={ connector = null }) { Text("Cancel") }
                } })
        }
        pageCard?.let { card ->
            val number = pageText.toIntOrNull()
            AlertDialog(onDismissRequest = { pageCard = null }, title = { Text("Page or slide") },
                text = { OutlinedTextField(pageText, { pageText = it.filter(Char::isDigit).take(6) }, singleLine = true) },
                confirmButton = {
                    TextButton(enabled = number != null && number > 0, onClick = {
                        store.updateCard(boardId, card.copy(page = requireNotNull(number) - 1, subtitle = "Page $number"))
                        pageCard = null
                        reload()
                    }) { Text("Save") }
                })
        }
        if (showNewNote) {
            AlertDialog(onDismissRequest = { showNewNote = false },
                title = { Text(if (editing == null) "New space note" else "Edit space note") },
                text = {
                    Column {
                        OutlinedTextField(noteTitle, { noteTitle = it.take(120) }, label = { Text("Title") }, singleLine = true)
                        Spacer(Modifier.height(8.dp))
                        OutlinedTextField(noteBody, { noteBody = it.take(4000) }, label = { Text("Text") }, maxLines = 8)
                    }
                },
                confirmButton = {
                    TextButton(enabled = noteTitle.isNotBlank() || noteBody.isNotBlank(), onClick = {
                        val title = noteTitle.ifBlank { noteBody.take(24) }
                        val old = editing
                        if (old == null) store.addNote(boardId, title, noteBody)
                        else store.updateCard(boardId, old.copy(title = title, reference = noteBody, subtitle = noteBody.take(280)))
                        editing = null
                        noteTitle = ""; noteBody = ""; showNewNote = false; reload()
                    }) { Text(if (editing == null) "Add" else "Save") }
                },
                dismissButton = { TextButton(onClick = { showNewNote = false }) { Text("Cancel") } })
        }
        focus?.let { card ->
            AlertDialog(onDismissRequest = { focus = null },
                title = { Text(card.title, maxLines = 2, overflow = TextOverflow.Ellipsis) },
                text = {
                    Column {
                        Text("${card.kind.name.lowercase().replaceFirstChar { it.uppercase() }} · ${card.subtitle}",
                            style = MaterialTheme.typography.labelMedium)
                        Spacer(Modifier.height(8.dp))
                        if (card.kind == SpaceCardKind.NOTE) Text(card.reference.ifBlank { "Empty note" })
                        else if (card.kind == SpaceCardKind.SCAN) Text("Offline scan session · ${card.subtitle}")
                        else Text(card.reference, maxLines = 4, overflow = TextOverflow.Ellipsis)
                    }
                },
                confirmButton = {
                    TextButton(onClick = {
                        focus = null
                        when (card.kind) {
                            SpaceCardKind.NOTE -> {
                                editing = card; noteTitle = card.title; noteBody = card.reference; showNewNote = true
                            }
                            SpaceCardKind.SCAN -> onOpenScan(card.reference)
                            SpaceCardKind.SPACE -> { boardId = card.reference; showBoards = false; selectedId = null }
                            SpaceCardKind.FILE, SpaceCardKind.IMAGE -> runCatching {
                                onOpenUri(Uri.parse(card.reference), card.page)
                            }
                            else -> Unit
                        }
                    }) { Text("Open") }
                },
                dismissButton = { TextButton(onClick = { focus = null }) { Text("Close") } })
        }
    }
}

private class Viewport {
    var offset by mutableStateOf(Offset.Zero)
    var scale by mutableStateOf(1f)
}

private fun JSONObject.origin() = Offset(getDouble("x").toFloat(),getDouble("y").toFloat())
private fun JSONArray.point(i: Int) = Offset(getDouble(i).toFloat(),getDouble(i+1).toFloat())
