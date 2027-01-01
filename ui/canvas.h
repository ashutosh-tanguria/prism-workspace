extern int prism_office_available(void);
#include <json-c/json.h>
typedef struct json_object J;
#define field json_object_object_get
#define setj json_object_object_add
#define js json_object_new_string
#define jd json_object_new_double
#define val(o, k) json_object_get_double(field(o, k))
#define str(o, k) json_object_get_string(field(o, k))
#define at json_object_array_get_idx
#define len(a) json_object_array_length(a)
#define push json_object_array_add
#define encode(o) json_object_to_json_string_ext(o, JSON_C_TO_STRING_PLAIN)
typedef struct {
    GdkPixbuf *image;
    char *path, *pending;
    int page;
    gint64 stamp, size;
    guint64 used;
    gboolean failed;
} BoardPreview;
typedef struct { double x, y, s; } BoardMap;
#define BOARD_PREVIEW_LIMIT 32
#define BOARD_HISTORY_BYTES (8u * 1024u * 1024u)
typedef struct {
    Doc *d;
    BoardMap projection;
    W *map;
    gboolean resizing;
    J *root, *nodes, *item;
    double x, y, z, ox, oy;
    W *area, *note, *pen, *eraser, *connect, *marker;
    J *first;
    GHashTable *selected;
    gboolean marquee, group_drag;
    double mq_x0, mq_y0, mq_x1, mq_y1;
    GQueue undo, redo;
    BoardPreview previews[BOARD_PREVIEW_LIMIT];
    guint64 preview_clock;
    guint preview_tick;
    gboolean preview_busy, appearance_set, dark, dots;
} Board;
static void board_redraw(Board *b) {
    gtk_widget_queue_draw(b->area);
    if (b->map) gtk_widget_queue_draw(b->map);
}
static void board_preview_clear(BoardPreview *p) {
    g_clear_object(&p->image);
    g_free(p->path); g_free(p->pending);
    *p = (BoardPreview){0};
}
static void board_schedule_previews(Board *b);
static void board_history_push(GQueue *q, const char *value) {
    gsize bytes = strlen(value) + 1;
    if (bytes > BOARD_HISTORY_BYTES) { g_queue_clear_full(q, g_free); return; }
    g_queue_push_head(q, g_strdup(value));
    gsize total = 0;
    for (GList *l = q->head; l; l = l->next) total += strlen(l->data) + 1;
    while (q->length > 32 || total > BOARD_HISTORY_BYTES) {
        char *old = g_queue_pop_tail(q);
        total -= strlen(old) + 1; g_free(old);
    }
}
static void board_free(void *p) {
    Board *b = p;
    if (b->preview_tick) g_source_remove(b->preview_tick);
    if (b->selected) g_hash_table_destroy(b->selected);
    for (int j = 0; j < BOARD_PREVIEW_LIMIT; j++) board_preview_clear(&b->previews[j]);
    json_object_put(b->root);
    g_queue_clear_full(&b->undo, g_free);
    g_queue_clear_full(&b->redo, g_free);
    g_free(b);
}
static void persist(Board *b) {
    if (!put(b->d->path, encode(b->root)))
        msg(b->d->s, "Board save failed • check available storage");
    board_redraw(b);
    board_schedule_previews(b);
}
static void board_open(Shell *s, const char *name);
static void checkpoint(Board *b) {
    board_history_push(&b->undo, encode(b->root));
    g_queue_clear_full(&b->redo, g_free);
}
static gboolean board_is_selected(Board *b, J *n) {
    const char *id = n ? str(n, "id") : NULL;
    return b->selected && id && g_hash_table_contains(b->selected, id);
}
static void board_select_set(Board *b, J *n, gboolean on) {
    const char *id = n ? str(n, "id") : NULL;
    if (!id) return;
    if (!b->selected) b->selected = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    if (on) g_hash_table_add(b->selected, g_strdup(id));
    else g_hash_table_remove(b->selected, id);
}
static void board_select_clear(Board *b) {
    if (b->selected) g_hash_table_remove_all(b->selected);
}
static guint board_select_count(Board *b) {
    return b->selected ? g_hash_table_size(b->selected) : 0;
}
static void board_auto_backup(Board *b, const char *reason) {
    if (!b || !b->root) return;
    S(hkey) = F("history:%s", b->d->path);
    S(raw) = get(hkey, "[]");
    J *list = json_tokener_parse(raw);
    if (!list || !json_object_is_type(list, json_type_array)) {
        if (list) json_object_put(list);
        list = json_object_new_array();
    }
    J *entry = json_object_new_object();
    g_autoptr(GDateTime) now = g_date_time_new_now_local();
    S(ts) = g_date_time_format(now, "%Y-%m-%d %H:%M:%S");
    setj(entry, "time", js(ts));
    setj(entry, "reason", js(reason ? reason : "Manual snapshot"));
    setj(entry, "cards", jd((double)len(b->nodes)));
    setj(entry, "data", js(encode(b->root)));
    push(list, entry);
    while (len(list) > 5) json_object_array_del_idx(list, 0, 1);
    put(hkey, encode(list));
    json_object_put(list);
}
static void board_restore_payload(Board *b, const char *saved, const char *notice) {
    J *root = saved ? json_tokener_parse(saved) : NULL;
    if (!root || !json_object_is_type(field(root, "nodes"), json_type_array) ||
        !json_object_is_type(field(root, "edges"), json_type_array)) {
        if (root) json_object_put(root);
        msg(b->d->s, "No usable snapshot for this Space");
        return;
    }
    if (strlen(encode(b->root)) + 1 > BOARD_HISTORY_BYTES) {
        json_object_put(root);
        msg(b->d->s, "Board exceeds Undo capacity • export a portable copy instead");
        return;
    }
    board_auto_backup(b, "Before restore");
    if (!put(b->d->path, saved)) {
        json_object_put(root);
        msg(b->d->s, "Restore failed");
        return;
    }
    checkpoint(b);
    json_object_put(b->root);
    b->root = root;
    b->nodes = field(root, "nodes");
    b->first = b->item = NULL;
    board_select_clear(b);
    board_redraw(b);
    board_schedule_previews(b);
    msg(b->d->s, notice);
}
static void board_history_restore_click(W *w, Board *b) {
    const char *data = g_object_get_data(G_OBJECT(w), "snap-data");
    if (data) board_restore_payload(b, data, "Backup restored • Undo returns to the preceding board");
    dismiss(w);
}
static void board_history_copy_click(W *w, Board *b) {
    const char *data = g_object_get_data(G_OBJECT(w), "snap-data");
    if (!data) return;
    S(id) = g_uuid_string_random();
    S(copy_key) = F("%s · recovery %.6s", b->d->path, id);
    if (!put(copy_key, data)) { msg(b->d->s, "Could not save recovered copy"); return; }
    dismiss(w);
    board_open(b->d->s, copy_key);
    msg(b->d->s, "Opened recovered backup as a separate Space");
}
static void board_recovery_dialog(W *w, Board *b) {
    (void)w;
    S(hkey) = F("history:%s", b->d->path);
    S(raw) = get(hkey, "[]");
    J *list = json_tokener_parse(raw);
    W *body = dialog(b->d->s, "Space recovery history", 480, 380);
    W *col = box(1, 8);
    APP(body, grow(scroll(col)));
    if (!list || !json_object_is_type(list, json_type_array) || !len(list)) {
        APP(col, cl(label("No automatic or manual backups yet."), "muted"));
    } else {
        for (int i = (int)len(list) - 1; i >= 0; i--) {
            J *e = at(list, i);
            const char *ts = str(e, "time") ?: "Backup";
            const char *reason = str(e, "reason") ?: "";
            const char *data = str(e, "data");
            S(summary) = F("%s  ·  %s  ·  %.0f cards", ts, reason, val(e, "cards"));
            APP(col, label(summary));
            if (data) {
                W *row = box(0, 6); APP(col, row);
                W *r1 = btn(row, NULL, "Restore (undoable)", board_history_restore_click, b);
                W *r2 = btn(row, NULL, "Open as copy", board_history_copy_click, b);
                g_object_set_data_full(G_OBJECT(r1), "snap-data", g_strdup(data), g_free);
                g_object_set_data_full(G_OBJECT(r2), "snap-data", g_strdup(data), g_free);
            }
        }
    }
    if (list) json_object_put(list);
}
static void board_new_subboard(W *w, Board *b) {
    (void)w;
    S(id) = g_uuid_string_random();
    S(title) = *TXT(b->note) ? g_strdup(TXT(b->note)) : F("Sub-board %.6s", id);
    S(key) = F("Space:%s · %.8s", title, id);
    J *child = json_object_new_object();
    setj(child, "prismVersion", json_object_new_int(1));
    setj(child, "parentSpace", js(b->d->path));
    setj(child, "nodes", json_object_new_array());
    setj(child, "edges", json_object_new_array());
    if (!put(key, encode(child))) { json_object_put(child); msg(b->d->s, "Could not create sub-board"); return; }
    json_object_put(child);
    checkpoint(b);
    J *card = json_object_new_object();
    S(cid) = g_uuid_string_random();
    setj(card, "id", js(cid));
    setj(card, "type", js("text"));
    setj(card, "text", js(title));
    setj(card, "prismSubBoard", js(key));
    setj(card, "x", jd(80 + (len(b->nodes) % 3) * 235 / b->z - b->x));
    setj(card, "y", jd(80 + (len(b->nodes) % 6 / 3) * 140 / b->z - b->y));
    setj(card, "width", jd(220));
    setj(card, "height", jd(116));
    push(b->nodes, card);
    if (*TXT(b->note)) gtk_editable_set_text(GTK_EDITABLE(b->note), "");
    persist(b);
    msg(b->d->s, "Sub-board created • double-click card to enter");
}
static void board_open_parent(W *w, Board *b) {
    (void)w;
    const char *parent = str(b->root, "parentSpace");
    if (parent && *parent) board_open(b->d->s, parent);
}
static void board_sel_all(W *w, Board *b) {
    (void)w;
    for (size_t i = 0; i < len(b->nodes); i++) {
        J *n = at(b->nodes, i);
        if (!field(n, "prismInk")) board_select_set(b, n, TRUE);
    }
    board_redraw(b);
    S(m) = F("%u cards selected", board_select_count(b));
    msg(b->d->s, m);
}
static void board_sel_clear(W *w, Board *b) {
    (void)w;
    board_select_clear(b);
    board_redraw(b);
}
static void board_sel_lock(W *w, Board *b) {
    gboolean lock = g_object_get_data(G_OBJECT(w), "lock-val") != NULL;
    if (!board_select_count(b)) return;
    checkpoint(b);
    for (size_t i = 0; i < len(b->nodes); i++) {
        J *n = at(b->nodes, i);
        if (board_is_selected(b, n)) setj(n, "locked", json_object_new_boolean(lock));
    }
    persist(b);
    msg(b->d->s, lock ? "Locked selected cards" : "Unlocked selected cards");
}
static double card_width(J *n);
static double card_height(J *n);

typedef struct { J *node; double start, size; size_t order; } BoardSlot;
static int board_slot_compare(const void *left, const void *right) {
    const BoardSlot *a = left, *b = right;
    if (a->start != b->start) return a->start < b->start ? -1 : 1;
    return (a->order > b->order) - (a->order < b->order);
}

static gboolean board_arrange_cards(Board *b, int mode) {
    gboolean vertical = mode >= 4;
    const char *axis = vertical ? "y" : "x";
    gboolean distribute = mode % 4 == 3;
    g_autofree BoardSlot *slots = g_new(BoardSlot, len(b->nodes));
    double start = G_MAXDOUBLE, end = -G_MAXDOUBLE, sum = 0;
    size_t count = 0;
    for (size_t i = 0; i < len(b->nodes); i++) {
        J *n = at(b->nodes, i);
        if (!board_is_selected(b,n) || field(n,"prismInk") || json_object_get_boolean(field(n,"locked"))) continue;
        double x = val(n,axis), size = vertical ? card_height(n) : card_width(n);
        slots[count++] = (BoardSlot){n,x,size,i};
        start = MIN(x,start);
        end = MAX(x+size,end);
        sum += size;
    }
    if (count < (distribute ? 3 : 2)) {
        return FALSE;
    }
    if (distribute) qsort(slots,count,sizeof(*slots),board_slot_compare);
    double gap = MAX(0.,(end-start-sum)/(count-1)), cursor = start;
    checkpoint(b);
    for (size_t i = 0; i < count; i++) {
        double target = distribute ? cursor : start + (end-start-slots[i].size)*(mode%4)/2.;
        setj(slots[i].node,axis,jd(target));
        cursor += slots[i].size + gap;
    }
    return TRUE;
}
static void board_arrange_selection(W *w, Board *b) {
    int mode = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "arrange"));
    if (!board_arrange_cards(b,mode)) {
        msg(b->d->s, mode % 4 == 3 ? "Select at least three unlocked cards" : "Select at least two unlocked cards");
        return;
    }
    persist(b);
    dismiss(w);
}
static void board_ungroup_selection(W *w, Board *b) {
    if (!board_select_count(b)) return;
    checkpoint(b);
    for (size_t i = 0; i < len(b->nodes); i++) {
        J *n = at(b->nodes, i);
        if (board_is_selected(b,n) && !json_object_get_boolean(field(n,"locked")))
            json_object_object_del(n,"prismCollection");
    }
    persist(b);
    dismiss(w);
}

static void board_sel_group(W *w, Board *b) {
    W *name_w = g_object_get_data(G_OBJECT(gtk_widget_get_parent(w)), "group-name");
    S(name) = g_strdup(name_w ? TXT(name_w) : "");
    g_strstrip(name);
    if (!*name || !board_select_count(b)) return;
    checkpoint(b);
    for (size_t i = 0; i < len(b->nodes); i++) {
        J *n = at(b->nodes, i);
        if (board_is_selected(b, n) && !json_object_get_boolean(field(n,"locked"))) setj(n, "prismCollection", js(name));
    }
    persist(b);
    dismiss(w);
    msg(b->d->s, "Grouped selected cards into frame");
}
static void board_duplicate_cards(Board *b) {
    checkpoint(b);
    size_t orig = len(b->nodes);
    g_autoptr(GHashTable) ids = g_hash_table_new_full(g_str_hash,g_str_equal,g_free,g_free);
    g_autoptr(GHashTable) next = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (size_t i = 0; i < orig; i++) {
        J *n = at(b->nodes, i);
        if (!board_is_selected(b, n)) continue;
        J *copy = json_tokener_parse(encode(n));
        S(id) = g_uuid_string_random();
        setj(copy, "id", js(id));
        setj(copy, "x", jd(val(copy, "x") + 28));
        setj(copy, "y", jd(val(copy, "y") + 28));
        json_object_object_del(copy, "locked");
        push(b->nodes, copy);
        g_hash_table_insert(ids,g_strdup(str(n,"id")),g_strdup(id));
        g_hash_table_add(next, g_strdup(id));
    }
    J *edges = field(b->root,"edges");
    size_t edge_count = len(edges);
    for (size_t i=0; i<edge_count; i++) {
        J *edge = at(edges,i);
        const char *from = str(edge,"fromNode"), *to = str(edge,"toNode");
        const char *a = from ? g_hash_table_lookup(ids,from) : NULL;
        const char *z = to ? g_hash_table_lookup(ids,to) : NULL;
        if (!a || !z) continue;
        J *copy = json_tokener_parse(encode(edge));
        S(id) = g_uuid_string_random();
        setj(copy,"id",js(id));
        setj(copy,"fromNode",js(a));
        setj(copy,"toNode",js(z));
        push(edges,copy);
    }
    if (b->selected) g_hash_table_destroy(b->selected);
    b->selected = g_steal_pointer(&next);
}
static void board_sel_duplicate(W *w, Board *b) {
    if (!board_select_count(b)) return;
    board_duplicate_cards(b);
    persist(b);
    msg(b->d->s, "Duplicated selected cards");
}
static void board_sel_delete(W *w, Board *b) {
    if (!board_select_count(b)) return;
    for (size_t i=0; i<len(b->nodes); i++) {
        J *n = at(b->nodes,i);
        if (json_object_get_boolean(field(n,"locked"))) board_select_set(b,n,FALSE);
    }
    if (!board_select_count(b)) {
        board_redraw(b);
        msg(b->d->s,"Locked cards were kept");
        return;
    }
    b->item = b->first = NULL;
    board_auto_backup(b, "Before deleting selected cards");
    checkpoint(b);
    J *edges = field(b->root, "edges");
    for (int k = (int)len(edges) - 1; k >= 0; k--) {
        J *e = at(edges, k);
        if ((b->selected && str(e, "fromNode") && g_hash_table_contains(b->selected, str(e, "fromNode"))) ||
            (b->selected && str(e, "toNode") && g_hash_table_contains(b->selected, str(e, "toNode"))))
            json_object_array_del_idx(edges, k, 1);
    }
    for (int i = (int)len(b->nodes) - 1; i >= 0; i--) {
        J *n = at(b->nodes, i);
        if (board_is_selected(b, n) && !json_object_get_boolean(field(n, "locked")))
            json_object_array_del_idx(b->nodes, i, 1);
    }
    board_select_clear(b);
    persist(b);
    dismiss(w);
    msg(b->d->s, "Deleted selected unlocked cards (auto-backup saved)");
}
static void board_sel_zorder(W *w, Board *b) {
    gboolean front = g_object_get_data(G_OBJECT(w), "front") != NULL;
    size_t n_len = len(b->nodes);
    if (n_len < 2 || !board_select_count(b)) return;
    checkpoint(b);
    J *reordered = json_object_new_array();
    if (front) {
        for (size_t i = 0; i < n_len; i++) {
            J *n = at(b->nodes, i);
            if (!board_is_selected(b, n)) json_object_array_add(reordered, json_object_get(n));
        }
        for (size_t i = 0; i < n_len; i++) {
            J *n = at(b->nodes, i);
            if (board_is_selected(b, n)) json_object_array_add(reordered, json_object_get(n));
        }
    } else {
        for (size_t i = 0; i < n_len; i++) {
            J *n = at(b->nodes, i);
            if (board_is_selected(b, n)) json_object_array_add(reordered, json_object_get(n));
        }
        for (size_t i = 0; i < n_len; i++) {
            J *n = at(b->nodes, i);
            if (!board_is_selected(b, n)) json_object_array_add(reordered, json_object_get(n));
        }
    }
    setj(b->root, "nodes", reordered);
    b->nodes = reordered;
    persist(b);
    board_redraw(b);
    msg(b->d->s, front ? "Brought selected cards to front" : "Sent selected cards to back");
}
static void board_selection_dialog(W *w, Board *b) {
    (void)w;
    S(hdr) = F("Multi-selection (%u selected)", board_select_count(b));
    W *body = dialog(b->d->s, hdr, 480, 430);
    APP(body, cl(label("Shift-click cards or Shift-drag empty space to marquee-select."), "muted"));
    W *r1 = box(0, 6); APP(body, r1);
    btn(r1, NULL, "Select all", board_sel_all, b);
    btn(r1, NULL, "Clear", board_sel_clear, b);
    btn(r1, NULL, "Duplicate", board_sel_duplicate, b);
    W *r2 = box(0, 6); APP(body, r2);
    W *lk = btn(r2, NULL, "Lock selected", board_sel_lock, b);
    g_object_set_data(G_OBJECT(lk), "lock-val", b);
    btn(r2, NULL, "Unlock selected", board_sel_lock, b);
    W *rz = box(0, 6); APP(body, rz);
    W *bf = btn(rz, NULL, "Bring to front", board_sel_zorder, b);
    g_object_set_data(G_OBJECT(bf), "front", b);
    btn(rz, NULL, "Send to back", board_sel_zorder, b);
    APP(body, cl(label("Arrange unlocked cards"), "section"));
    const char *names[] = {"Left","Center","Right","Space across","Top","Middle","Bottom","Space down"};
    for (int axis=0; axis<2; axis++) {
        W *row = box(0,6); APP(body,row);
        for (int i=axis*4;i<axis*4+4;i++) {
            W *action = btn(row,NULL,names[i],board_arrange_selection,b);
            g_object_set_data(G_OBJECT(action),"arrange",GINT_TO_POINTER(i));
        }
    }
    W *gname = entry("Frame / collection path (e.g. Week 1/Notes)");
    W *grow_box = box(0, 6); APP(body, grow_box);
    APP(grow_box, wide(gname));
    g_object_set_data(G_OBJECT(grow_box), "group-name", gname);
    btn(grow_box, NULL, "Group", board_sel_group, b);
    btn(grow_box, NULL, "Ungroup", board_ungroup_selection, b);
    cl(btn(body, NULL, "Delete selected unlocked cards", board_sel_delete, b), "destructive-action");
}
static void board_snapshot(W *w, Board *b) {
    S(key) = F("snapshot:%s", b->d->path);
    if (!g_object_get_data(G_OBJECT(w),"restore")) {
        board_auto_backup(b, "Manual snapshot");
        msg(b->d->s, put(key,encode(b->root)) ? "Board snapshot saved • linked files stay in place" : "Snapshot failed");
        return;
    }
    S(saved) = get(key,NULL);
    board_restore_payload(b, saved, "Snapshot restored • Undo returns to the preceding board");
}
static void history(W *w, Board *b) {
    gboolean undo = EQ(gtk_widget_get_tooltip_text(w), "Undo");
    GQueue *q = undo ? &b->undo : &b->redo;
    S(t) = g_queue_pop_head(q);
    if (!t)
        return;
    board_history_push(undo ? &b->redo : &b->undo, encode(b->root));
    json_object_put(b->root);
    b->root = json_tokener_parse(t);
    b->nodes = field(b->root, "nodes");
    b->first = b->item = NULL;
    board_select_clear(b);
    persist(b);
}
static void add_card(Doc *d, const char *p, double x, double y) {
    Board *b = d->board;
    checkpoint(b);
    J *n = json_object_new_object();
    S(id) = g_uuid_string_random();
    setj(n, "id", js(id));
    setj(n, "x", jd(x / b->z - b->x));
    setj(n, "y", jd(y / b->z - b->y));
    setj(n, "width", jd(215));
    setj(n, "height", jd(p ? 184 : 112));
    setj(n, "type", js(p ? "file" : "text"));
    if (p)
        setj(n, "file", js(p));
    else
        setj(n, "text", js(TXT(b->note)));
    push(b->nodes, n);
    persist(b);
}
typedef struct { GWeakRef owner; } BoardPicker;
static void board_pack_children(J *board, J *bundle, GHashTable *seen, int depth) {
    if (depth > 8 || !board || !bundle) return;
    J *nodes = field(board, "nodes");
    if (!nodes) return;
    for (size_t i = 0; i < len(nodes); i++) {
        J *n = at(nodes, i);
        const char *sub = str(n, "prismSubBoard");
        if (!sub || !*sub || g_hash_table_contains(seen, sub)) continue;
        if (g_hash_table_size(seen) >= 32) return;
        g_hash_table_add(seen, g_strdup(sub));
        S(raw) = get(sub, NULL);
        J *child = raw ? json_tokener_parse(raw) : NULL;
        if (!child || !json_object_is_type(field(child, "nodes"), json_type_array)) {
            if (child) json_object_put(child);
            continue;
        }
        setj(bundle, sub, child);
        board_pack_children(child, bundle, seen, depth + 1);
    }
}
static void bundle_destination(GtkNativeDialog *dialog, int response, BoardPicker *picker) {
    g_autoptr(GObject) owner = g_weak_ref_get(&picker->owner);
    Board *b = owner ? g_object_get_data(owner,"board") : NULL;
    if (b && response == GTK_RESPONSE_ACCEPT) {
        g_autoptr(GFile) file = gtk_file_chooser_get_file(GTK_FILE_CHOOSER(dialog));
        S(path) = file ? g_file_get_path(file) : NULL;
        S(snapshot) = scratch("json");
        J *copy = json_tokener_parse(encode(b->root));
        if (copy) {
            J *subs = json_object_new_object();
            g_autoptr(GHashTable) seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
            g_hash_table_add(seen, g_strdup(b->d->path));
            board_pack_children(copy, subs, seen, 0);
            if (json_object_object_length(subs) > 0) setj(copy, "subBoards", subs);
            else json_object_put(subs);
        }
        if (path && copy && g_file_set_contents_full(snapshot,encode(copy),-1,G_FILE_SET_CONTENTS_CONSISTENT,0600,NULL)) {
            S(dest) = g_str_has_suffix(path,".prismspace") ? g_strdup(path) : F("%s.prismspace",path);
            job(b->d->s,NULL,"space-pack",dest,(char *[]){snapshot,NULL},NULL);
        } else msg(b->d->s,"Choose a local destination with enough space");
        if (copy) json_object_put(copy);
    }
    g_weak_ref_clear(&picker->owner);
    g_free(picker);
    g_object_unref(dialog);
}
static void board_bundle(W *w, Board *b) {
    GtkFileChooserNative *picker = gtk_file_chooser_native_new("Save Space including all linked files",
        GTK_WINDOW(b->d->s->win), GTK_FILE_CHOOSER_ACTION_SAVE, "Save copy", "Cancel");
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(picker),"Workspace.prismspace");
    BoardPicker *data = g_new0(BoardPicker,1);
    g_weak_ref_init(&data->owner,b->d->root);
    ON(picker,"response",bundle_destination,data);
    gtk_native_dialog_show(GTK_NATIVE_DIALOG(picker));
}
static void board_pick_done(GtkNativeDialog *dialog, int response, BoardPicker *picker) {
    g_autoptr(GObject) owner = g_weak_ref_get(&picker->owner);
    Board *b = owner ? g_object_get_data(owner, "board") : NULL;
    if (b && response == GTK_RESPONSE_ACCEPT) {
        g_autoptr(GListModel) files = gtk_file_chooser_get_files(GTK_FILE_CHOOSER(dialog));
        guint n = MIN(64, g_list_model_get_n_items(files));
        for (guint j = 0; j < n; j++) {
            g_autoptr(GFile) file = g_list_model_get_item(files, j);
            S(path) = g_file_get_path(file);
            if (path) add_card(b->d, path, 40 + (j % 3) * 235 * b->z, 40 + (j / 3) * 204 * b->z);
        }
        msg(b->d->s, "Linked files • double-click a card to open");
    }
    g_weak_ref_clear(&picker->owner); g_free(picker); g_object_unref(dialog);
}
static void board_pick(W *w, Board *b) {
    GtkFileChooserNative *picker = gtk_file_chooser_native_new("Add files to Space",
        GTK_WINDOW(b->d->s->win), GTK_FILE_CHOOSER_ACTION_OPEN, "Add files", "Cancel");
    gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(picker), TRUE);
    BoardPicker *data = g_new0(BoardPicker, 1);
    g_weak_ref_init(&data->owner, b->d->root);
    ON(picker, "response", board_pick_done, data);
    gtk_native_dialog_show(GTK_NATIVE_DIALOG(picker));
}
static void board_pick_folder(W *w, Board *b) {
    (void)w;
    GtkFileChooserNative *picker = gtk_file_chooser_native_new("Add folder to Space",
        GTK_WINDOW(b->d->s->win), GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER, "Add folder", "Cancel");
    BoardPicker *data = g_new0(BoardPicker, 1);
    g_weak_ref_init(&data->owner, b->d->root);
    ON(picker, "response", board_pick_done, data);
    gtk_native_dialog_show(GTK_NATIVE_DIALOG(picker));
}
static void add_note(W *w, Board *b) {
    if (*TXT(b->note)) {
        add_card(b->d, NULL, 65 + len(b->nodes) % 3 * 232, 65 + len(b->nodes) % 6 / 3 * 132);
        gtk_editable_set_text(GTK_EDITABLE(b->note), "");
    }
}
static void rounded(cairo_t *c, double x, double y, double w, double h) {
    cairo_new_sub_path(c);
    cairo_arc(c, x + w - 13, y + 13, 13, -G_PI_2, 0);
    cairo_arc(c, x + w - 13, y + h - 13, 13, 0, G_PI_2);
    cairo_arc(c, x + 13, y + h - 13, 13, G_PI_2, G_PI);
    cairo_arc(c, x + 13, y + 13, 13, G_PI, 3 * G_PI_2);
    cairo_close_path(c);
}
static double card_width(J *n) { double w = val(n, "width"); return w >= 100 && w <= 2000 ? w : 215; }
static double card_height(J *n) { double h = val(n, "height"); return h >= 80 && h <= 2000 ? h : 112; }
#include "card_links.h"
static BoardPreview *board_preview(Board *b, const char *path, int page) {
    for (int i = 0; i < BOARD_PREVIEW_LIMIT; i++) {
        BoardPreview *p = &b->previews[i];
        if (p->path && p->page == page && EQ(p->path, path)) { p->used = ++b->preview_clock; return p; }
    }
    return NULL;
}
static void board_preview_ready(Doc *d, const char *out) {
    Board *b = d->board;
    if (!b) { g_unlink(out); return; }
    b->preview_busy = FALSE;
    for (int j = 0; j < BOARD_PREVIEW_LIMIT; j++) {
        BoardPreview *p = &b->previews[j];
        if (!p->pending || !EQ(p->pending, out)) continue;
        g_clear_pointer(&p->pending, g_free);
        // Only small worker-generated PNG previews are decoded on the UI thread.
        GStatBuf st;
        if (!g_stat(out, &st) && st.st_size > 0 && st.st_size <= 2 * 1024 * 1024)
            p->image = gdk_pixbuf_new_from_file_at_scale(out, 320, 320, TRUE, NULL);
        p->failed = !p->image;
        break;
    }
    g_unlink(out);
    board_redraw(b);
    board_schedule_previews(b);
}
static gboolean board_preview_load(gpointer data) {
    Board *b = data; b->preview_tick = 0;
    if (b->preview_busy || !gtk_widget_get_mapped(b->area) || b->z < .5) return G_SOURCE_REMOVE;
    double vw = gtk_widget_get_width(b->area) / b->z, vh = gtk_widget_get_height(b->area) / b->z;
    int eligible=0;
    for (size_t i = 0; i < len(b->nodes) && eligible < BOARD_PREVIEW_LIMIT; i++) {
        J *n = at(b->nodes, i); const char *path = str(n, "file");
        if (!path || val(n,"x")+b->x+card_width(n)<0 ||
            val(n,"y")+b->y+card_height(n)<0 || val(n,"x")+b->x>vw || val(n,"y")+b->y>vh) continue;
        if (!g_path_is_absolute(path)) continue;
        GStatBuf st;
        gboolean missing = g_stat(path, &st) != 0;
        // Transient availability never becomes part of the board or its undo log.
        if (missing != (json_object_get_userdata(n) != NULL)) {
            json_object_set_userdata(n, GINT_TO_POINTER(missing), NULL);
            board_redraw(b);
        }
        if (missing || !S_ISREG(st.st_mode)) continue;
        S(mime) = g_content_type_guess(path, NULL, 0, NULL);
        gboolean pdf = EQ(mime,"application/pdf");
        S(ext)=g_ascii_strdown(strrchr(path,'.')?:"",-1);
        gboolean office=EQ(ext,".ppt")||EQ(ext,".pptx")||EQ(ext,".odp")||EQ(ext,".doc")||
            EQ(ext,".docx")||EQ(ext,".odt")||EQ(ext,".xls")||EQ(ext,".xlsx")||EQ(ext,".ods");
        gboolean video=EQ(ext,".mp4")||EQ(ext,".mov")||EQ(ext,".mkv")||EQ(ext,".webm")||
            EQ(ext,".avi")||EQ(ext,".m4v")||EQ(ext,".ogv");
        if (office && !prism_office_available()) continue;
        if (!pdf && !office && !video && !g_str_has_prefix(mime,"image/")) continue;
        eligible++;
        int page = MAX(1, card_page(n));
        BoardPreview *p = board_preview(b,path,page);
        if (p && p->stamp == st.st_mtime && p->size == st.st_size) continue;
        if (!p) {
            for (int j=0;j<BOARD_PREVIEW_LIMIT;j++) {
                BoardPreview *q=&b->previews[j];
                if (!q->pending && (!p || q->used<p->used)) p=q;
            }
        }
        if (!p) break;
        board_preview_clear(p); p->path=g_strdup(path); p->stamp=st.st_mtime; p->size=st.st_size;
        p->used=++b->preview_clock; p->pending=scratch("png"); b->preview_busy=TRUE;
        p->page = page;
        S(number) = F("%d", page);
        job(b->d->s,b->d,pdf?"space-mini":office?"space-office":video?"space-video":"space-thumb",p->pending,(char *[]){p->path,pdf || office ? number : NULL,NULL},board_preview_ready);
        break;
    }
    return G_SOURCE_REMOVE;
}
static void board_schedule_previews(Board *b) {
    if (b->preview_busy) {
        for (int j=0;j<BOARD_PREVIEW_LIMIT;j++) {
            BoardPreview *p=&b->previews[j];
            if (p->pending && !preview_job_active(p->pending)) {
                g_clear_pointer(&p->pending,g_free); p->failed=TRUE; b->preview_busy=FALSE;
            }
        }
    }
    if (b->area && !b->preview_tick && !b->preview_busy && gtk_widget_get_mapped(b->area))
        b->preview_tick=g_timeout_add(90,board_preview_load,b);
}
static void links(Board *, cairo_t *);
static void board_read_style(Board *b) {
    b->dark=pref("board-dark",active.dark); b->dots=pref("dots",1);
    b->appearance_set=TRUE;
}
static void board_refresh_style(Doc *d) {
    Board *b=d->board;
    if (!b) return;
    board_read_style(b);
    if (b->area) board_redraw(b);
}
// Frames follow member bounds so undo and portable imports need no duplicate geometry.
static void board_sections(Board *b,cairo_t *c) {
    g_autoptr(GHashTable) groups=g_hash_table_new_full(g_str_hash,g_str_equal,NULL,g_free);
    for (size_t i=0;i<len(b->nodes);i++) {
        J *n=at(b->nodes,i);
        const char *name=str(n,"prismCollection");
        if (!name || !*name || field(n,"prismInk")) continue;
        double *r=g_hash_table_lookup(groups,name);
        if (!r) {
            r=g_new(double,4);
            r[0]=r[2]=val(n,"x"); r[1]=r[3]=val(n,"y");
            g_hash_table_insert(groups,(void*)name,r);
        }
        r[0]=MIN(r[0],val(n,"x")); r[1]=MIN(r[1],val(n,"y"));
        r[2]=MAX(r[2],val(n,"x")+card_width(n)); r[3]=MAX(r[3],val(n,"y")+card_height(n));
    }
    GHashTableIter it;
    gpointer key,value;
    g_hash_table_iter_init(&it,groups);
    cairo_save(c);
    g_autoptr(PangoLayout) caption=pango_cairo_create_layout(c);
    pango_layout_set_single_paragraph_mode(caption,TRUE);
    pango_layout_set_ellipsize(caption,PANGO_ELLIPSIZE_END);
    while (g_hash_table_iter_next(&it,&key,&value)) {
        double *r=value;
        rounded(c,r[0]-14,r[1]-44,r[2]-r[0]+28,r[3]-r[1]+58);
        cairo_set_source_rgba(c,.48,.53,.78,.09);
        cairo_fill_preserve(c);
        cairo_set_line_width(c,1.5);
        cairo_set_source_rgba(c,.48,.53,.78,.9);
        cairo_stroke(c);
        pango_layout_set_width(caption,MIN(1200.,r[2]-r[0])*PANGO_SCALE);
        pango_layout_set_text(caption,key,-1);
        cairo_move_to(c,r[0],r[1]-35);
        pango_cairo_show_layout(c,caption);
    }
    cairo_restore(c);
}
static void paint_board(GtkDrawingArea *a, cairo_t *c, int w, int h, void *data) {
    Board *b = data;
    double z = b->z;
    if (!b->appearance_set) board_read_style(b);
    gboolean dark = b->dark;
    GdkRGBA bg;
    gdk_rgba_parse(&bg, dark ? (active.dark ? active.base : "#1b1726") : "#faf6f3");
    gdk_cairo_set_source_rgba(c, &bg);
    cairo_paint(c);
    double gap = MAX(12, 24 * z);
    cairo_set_source_rgba(c, .71, .51, .49, b->dots ? .42 : 0);
    for (double i = fmod(b->x * z, gap); i < w; i += gap)
        for (double j = fmod(b->y * z, gap); j < h; j += gap)
            cairo_rectangle(c, i, j, 1.5, 1.5);
    cairo_fill(c);
    cairo_scale(c, z, z);
    cairo_translate(c, b->x, b->y);
    board_sections(b,c);
    links(b, c);
    for (size_t i = 0; i < len(b->nodes); i++) {
        J *n = at(b->nodes, i);
        double x = val(n, "x"), y = val(n, "y");
        J *ink = field(n, "prismInk");
        if (ink) {
            if (field(n, "minX") &&
                (x + b->x + val(n, "maxX") < -10 || y + b->y + val(n, "maxY") < -10 ||
                 x + b->x + val(n, "minX") > w / z + 10 || y + b->y + val(n, "minY") > h / z + 10))
                continue;
            gboolean marker = val(n, "marker");
            cairo_set_source_rgba(c, .95, .42, .33, marker ? .45 : 1);
            cairo_set_line_width(c, marker ? 16 : 3);
            cairo_set_line_cap(c, CAIRO_LINE_CAP_ROUND);
            cairo_set_line_join(c, CAIRO_LINE_JOIN_ROUND);
            for (size_t k = 0; k + 1 < len(ink); k += 2)
                cairo_line_to(c, json_object_get_double(at(ink, k)) + x,
                              json_object_get_double(at(ink, k + 1)) + y);
            cairo_stroke(c);
            continue;
        }
        double cw=card_width(n), ch=card_height(n);
        if (x + b->x + cw < 0 || y + b->y + ch < 0 || x + b->x > w / z || y + b->y > h / z)
            continue;
        const char *f = str(n, "file");
        gboolean missing = f && json_object_get_userdata(n);
        rounded(c, x, y + 4, cw, ch);
        cairo_set_source_rgba(c, .12, .15, .28, .09);
        cairo_fill(c);
        rounded(c, x, y, cw, ch);
        const char *subboard = str(n, "prismSubBoard");
        if (dark) {
            if (subboard && *subboard) cairo_set_source_rgb(c, .16, .22, .32);
            else cairo_set_source_rgb(c, f ? .22 : .36, f ? .16 : .21, f ? .21 : .24);
        } else {
            if (subboard && *subboard) cairo_set_source_rgb(c, .90, .94, 1);
            else cairo_set_source_rgb(c, f ? .99 : 1, f ? .99 : .93, f ? .99 : .81);
        }
        cairo_fill_preserve(c);
        if (board_is_selected(b, n)) {
            cairo_set_line_width(c, 2.6 / z);
            cairo_set_source_rgba(c, .18, .52, .98, .98);
        } else {
            cairo_set_line_width(c, 1. / z);
            cairo_set_source_rgba(c, .88, .55, .53, .38);
        }
        cairo_stroke(c);
        cairo_set_line_width(c, 1.);
        if (z < .28)
            continue;
        S(name) = f ? g_path_get_basename(f) : g_strdup(str(n, "text"));
        g_autoptr(PangoLayout) l = pango_cairo_create_layout(c);
        pango_layout_set_font_description(
            l, gtk_widget_get_pango_context(GTK_WIDGET(a))
                   ? pango_context_get_font_description(gtk_widget_get_pango_context(GTK_WIDGET(a)))
                   : NULL);
        pango_layout_set_height(l, -1);
        pango_layout_set_width(l, (cw - 57) * PANGO_SCALE);
        pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
        if (dark)
            cairo_set_source_rgb(c, 1, .73, .62);
        else
            cairo_set_source_rgb(c, .53, .24, .31);
        cairo_move_to(c, x + 16, y + 13);
        const char *kind = subboard && *subboard ? "Sub-board · Open ↗" : "Note";
        if (f) {
            S(ext) = g_ascii_strdown(strrchr(f, '.') ?: "", -1);
            gboolean folder = g_file_test(f, G_FILE_TEST_IS_DIR);
            gboolean video = EQ(ext, ".mp4") || EQ(ext, ".mov") || EQ(ext, ".mkv") ||
                EQ(ext, ".webm") || EQ(ext, ".avi") || EQ(ext, ".m4v") || EQ(ext, ".ogv");
            kind = folder ? "Folder · Open ↗" : video ? "Video · Open ↗" : EQ(ext, ".pdf") ? "PDF · Open ↗" :
                EQ(ext, ".ppt") || EQ(ext, ".pptx") || EQ(ext, ".odp") ? "Slides · Open ↗" :
                EQ(ext, ".doc") || EQ(ext, ".docx") || EQ(ext, ".odt") ? "Document · Open ↗" : "File · Open ↗";
            S(target) = card_page(n) ? F("%s %d · Open ↗", EQ(ext, ".pdf") ? "Page" : "Slide", card_page(n)) : NULL;
            pango_layout_set_text(l, missing ? "Missing · Relink ↗" : target ?: kind, -1);
        } else pango_layout_set_text(l, kind, -1);
        const char *collection=str(n,"prismCollection");
        if (collection && *collection) {
            S(badge)=F("%s  ·  %s",pango_layout_get_text(l),collection);
            pango_layout_set_text(l,badge,-1);
        }
        pango_cairo_show_layout(c, l);
        if (dark)
            cairo_set_source_rgb(c, .99, .94, .91);
        else
            cairo_set_source_rgb(c, .16, .10, .15);
        cairo_move_to(c, x + cw - 32, y + 10);
        pango_layout_set_text(l, "•••", -1);
        pango_cairo_show_layout(c, l);
        pango_layout_set_width(l, (cw - 32) * PANGO_SCALE);
        pango_layout_set_height(l, (f && ch >= 145 ? 22 : ch - 50) * PANGO_SCALE);
        pango_layout_set_single_paragraph_mode(l, f != NULL);
        BoardPreview *compact=f&&!missing&&ch<145&&cw>=150?board_preview(b,f,MAX(1,card_page(n))):NULL;
        double label_x=x+16;
        if (compact && compact->image) {
            double iw=gdk_pixbuf_get_width(compact->image),ih=gdk_pixbuf_get_height(compact->image);
            double slot=MIN(54.,ch-52.);
            double sc=MIN(55./iw,slot/ih);
            cairo_save(c); cairo_translate(c,x+12+(55-iw*sc)/2,y+42+(slot-ih*sc)/2);
            cairo_scale(c,sc,sc); gdk_cairo_set_source_pixbuf(c,compact->image,0,0); cairo_paint(c); cairo_restore(c);
            label_x=x+76; pango_layout_set_width(l,(cw-90)*PANGO_SCALE);
        }
        cairo_save(c);
        cairo_rectangle(c, label_x, y + 40, x + cw - 12 - label_x, f && ch >= 145 ? 28 : ch - 46);
        cairo_clip(c);
        cairo_move_to(c, label_x, y + 42);
        pango_layout_set_text(l, name ? name : "Untitled", -1);
        pango_cairo_show_layout(c, l);
        cairo_restore(c);
        if (f && ch >= 145) {
            double px=x+12, py=y+70, pw=cw-24, ph=ch-82;
            cairo_save(c);
            rounded(c,px,py,pw,ph); cairo_clip(c);
            cairo_set_source_rgba(c, dark?.07:.80, dark?.05:.75, dark?.09:.78, .64); cairo_paint(c);
            BoardPreview *preview=board_preview(b,f,MAX(1,card_page(n)));
            if (!missing && preview && preview->image) {
                double iw=gdk_pixbuf_get_width(preview->image), ih=gdk_pixbuf_get_height(preview->image);
                double scale=MIN(pw/iw,ph/ih);
                cairo_translate(c,px+(pw-iw*scale)/2,py+(ph-ih*scale)/2);
                cairo_scale(c,scale,scale); gdk_cairo_set_source_pixbuf(c,preview->image,0,0); cairo_paint(c);
            } else {
                cairo_set_source_rgba(c,dark?1:.22,dark?.87:.14,dark?.84:.19,.75);
                cairo_move_to(c,px+10,py+23);
                pango_layout_set_width(l,(pw-20)*PANGO_SCALE);
                pango_layout_set_height(l,(ph-22)*PANGO_SCALE);
                pango_layout_set_text(l,missing?"Locate the original file":preview&&preview->failed?"Preview unavailable":"Linked resource · open above",-1);
                pango_cairo_show_layout(c,l);
            }
            cairo_restore(c);
        }
        cairo_save(c);
        cairo_translate(c, x + cw, y + ch);
        cairo_scale(c, 1. / z, 1. / z);
        cairo_set_line_width(c, 1.6);
        cairo_set_source_rgba(c, dark ? 1 : .38, dark ? .79 : .16, dark ? .74 : .24, .8);
        for (int k = 9; k <= 14; k += 5) {
            cairo_move_to(c, -k, -5);
            cairo_line_to(c, -5, -k);
        }
        cairo_stroke(c);
        cairo_restore(c);
        if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->connect))) {
            cairo_arc(c,x+cw,y+ch/2,(n==b->first ? 9 : 6)/z,0,2*G_PI);
            cairo_set_source_rgb(c,.88,.39,.28);
            cairo_fill_preserve(c);
            cairo_set_source_rgb(c,1,1,1);
            cairo_set_line_width(c,2/z);
            cairo_stroke(c);
        }
    }
    if (b->marquee) {
        double rx = MIN(b->mq_x0, b->mq_x1), ry = MIN(b->mq_y0, b->mq_y1);
        double rw = fabs(b->mq_x1 - b->mq_x0), rh = fabs(b->mq_y1 - b->mq_y0);
        cairo_rectangle(c, rx, ry, rw, rh);
        cairo_set_source_rgba(c, .18, .52, .98, .12);
        cairo_fill_preserve(c);
        cairo_set_line_width(c, 1.4 / z);
        cairo_set_source_rgba(c, .18, .52, .98, .85);
        cairo_stroke(c);
    }
    board_schedule_previews(b);
}
static J *hit(Board *b, double x, double y) {
    x = x / b->z - b->x;
    y = y / b->z - b->y;
    for (int i = (int)len(b->nodes) - 1; i >= 0; i--) {
        J *n = at(b->nodes, i);
        double a = x - val(n, "x"), c = y - val(n, "y");
        if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->connect)) && !field(n,"prismInk") &&
            hypot(a-card_width(n),c-card_height(n)/2)*b->z <= 11) return n;
        if (!field(n, "prismInk") && a >= 0 && c >= 0 && a <= card_width(n) && c <= card_height(n))
            return n;
    }
    return NULL;
}
#include "board_view.h"
static void drag_begin(GtkGestureDrag *g, double x, double y, Board *b) {
    if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->connect)) ||
        gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->eraser))) {
        gtk_gesture_set_state(GTK_GESTURE(g), GTK_EVENT_SEQUENCE_DENIED);
        return;
    }
    b->resizing = FALSE;
    b->marquee = FALSE;
    b->group_drag = FALSE;
    GdkModifierType mods = gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(g));
    b->item = hit(b, x, y);
    if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->pen)) ||
        gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->marker))) {
        checkpoint(b);
        J *n = b->item = json_object_new_object(), *a = json_object_new_array();
        S(id) = g_uuid_string_random();
        setj(n, "type", js("text"));
        setj(n, "text", js(""));
        setj(n, "id", js(id));
        setj(n, "width", jd(1));
        setj(n, "height", jd(1));
        setj(n, "x", jd(x / b->z - b->x));
        setj(n, "y", jd(y / b->z - b->y));
        setj(n, "prismInk", a);
        setj(n, "marker", jd(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->marker))));
        push(a, jd(0));
        push(a, jd(0));
        push(b->nodes, n);
        return;
    }
    if (b->item && json_object_get_boolean(field(b->item,"locked"))) {
        b->item=NULL;
        gtk_gesture_set_state(GTK_GESTURE(g),GTK_EVENT_SEQUENCE_DENIED);
        return;
    }
    if (b->item) {
        checkpoint(b);
        b->resizing = board_grip(b, b->item, x, y);
        b->group_drag = !b->resizing && board_is_selected(b, b->item) && board_select_count(b) > 1;
        b->ox = b->resizing ? card_width(b->item) : val(b->item, "x");
        b->oy = b->resizing ? card_height(b->item) : val(b->item, "y");
    } else if (mods & GDK_SHIFT_MASK) {
        b->marquee = TRUE;
        b->mq_x0 = b->mq_x1 = x / b->z - b->x;
        b->mq_y0 = b->mq_y1 = y / b->z - b->y;
    } else {
        b->ox = b->x;
        b->oy = b->y;
    }
}
static void drag_update(GtkGestureDrag *g, double x, double y, Board *b) {
    x /= b->z;
    y /= b->z;
    if (b->item) {
        J *a = field(b->item, "prismInk");
        if (a) {
            if (len(a) >= 65536 || hypot(x - json_object_get_double(at(a, len(a) - 2)),
                                         y - json_object_get_double(at(a, len(a) - 1))) *
                                           b->z <
                                       .75)
                return;
            setj(b->item, "minX", jd(MIN(x, val(b->item, "minX"))));
            setj(b->item, "maxX", jd(MAX(x, val(b->item, "maxX"))));
            setj(b->item, "minY", jd(MIN(y, val(b->item, "minY"))));
            setj(b->item, "maxY", jd(MAX(y, val(b->item, "maxY"))));
            push(a, jd(x));
            push(a, jd(y));
        } else if (b->resizing) {
            board_card_resize(b, x, y);
        } else {
            double dx = b->ox + x - val(b->item, "x"), dy = b->oy + y - val(b->item, "y");
            const char *group=str(b->item,"prismCollection");
            if (b->group_drag) {
                for (size_t j = 0; j < len(b->nodes); j++) {
                    J *other = at(b->nodes, j);
                    if (other == b->item || json_object_get_boolean(field(other, "locked")) || !board_is_selected(b, other))
                        continue;
                    setj(other, "x", jd(val(other, "x") + dx));
                    setj(other, "y", jd(val(other, "y") + dy));
                }
            } else if (group && *group && (gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(g)) & GDK_SHIFT_MASK)) {
                S(prefix)=F("%s/",group);
                for(size_t j=0;j<len(b->nodes);j++) {
                    J *other=at(b->nodes,j);
                    const char *path=str(other,"prismCollection");
                    if(other==b->item || json_object_get_boolean(field(other,"locked")) || !path || (!EQ(path,group) && !g_str_has_prefix(path,prefix))) continue;
                    setj(other,"x",jd(val(other,"x")+dx));
                    setj(other,"y",jd(val(other,"y")+dy));
                }
            }
            setj(b->item, "x", jd(b->ox + x));
            setj(b->item, "y", jd(b->oy + y));
        }
    } else if (b->marquee) {
        double start_x = 0, start_y = 0;
        gtk_gesture_drag_get_start_point(g, &start_x, &start_y);
        b->mq_x1 = start_x / b->z - b->x + x;
        b->mq_y1 = start_y / b->z - b->y + y;
    } else {
        b->x = b->ox + x;
        b->y = b->oy + y;
    }
    board_redraw(b);
}
static void drag_end(GtkGestureDrag *g, double x, double y, Board *b) {
    (void)g; (void)x; (void)y;
    if (b->marquee) {
        double rx0 = MIN(b->mq_x0, b->mq_x1), rx1 = MAX(b->mq_x0, b->mq_x1);
        double ry0 = MIN(b->mq_y0, b->mq_y1), ry1 = MAX(b->mq_y0, b->mq_y1);
        board_select_clear(b);
        for (size_t i = 0; i < len(b->nodes); i++) {
            J *n = at(b->nodes, i);
            if (field(n, "prismInk")) continue;
            double nx0 = val(n, "x"), ny0 = val(n, "y");
            double nx1 = nx0 + card_width(n), ny1 = ny0 + card_height(n);
            if (nx1 >= rx0 && nx0 <= rx1 && ny1 >= ry0 && ny0 <= ry1)
                board_select_set(b, n, TRUE);
        }
        b->marquee = FALSE;
        S(m) = F("%u cards selected", board_select_count(b));
        msg(b->d->s, m);
        board_redraw(b);
        return;
    }
    if (b->item)
        persist(b);
    b->item = NULL;
    b->resizing = FALSE;
    b->group_drag = FALSE;
}
static void dbl(GtkGestureClick *g, int count, double x, double y, Board *b) {
    if (count != 2)
        return;
    J *n = hit(b, x, y);
    if (n) card_open(b, n);
}
static gboolean wheel(GtkEventControllerScroll *c, double dx, double dy, Board *b) {
    if (c && gtk_event_controller_scroll_get_unit(c)==GDK_SCROLL_UNIT_SURFACE &&
        !(gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(c)) & GDK_CONTROL_MASK)) {
        b->x -= dx/b->z;
        b->y -= dy/b->z;
        board_redraw(b);
        return TRUE;
    }
    double speed = c && gtk_event_controller_scroll_get_unit(c)==GDK_SCROLL_UNIT_SURFACE ? .003 : .12;
    double z = CLAMP(b->z * exp(-dy * speed), .001, 5);
    double px=gtk_widget_get_width(b->area)/2., py=gtk_widget_get_height(b->area)/2.;
    GdkEvent *ev=c?gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(c)):NULL;
    GtkNative *native=gtk_widget_get_native(b->area);
    double ex,ey;
    if (ev && native && gdk_event_get_position(ev,&ex,&ey)) {
        graphene_point_t from=GRAPHENE_POINT_INIT(ex,ey),to;
        if (gtk_widget_compute_point(GTK_WIDGET(native),b->area,&from,&to)) { px=to.x; py=to.y; }
    }
    double scale = 1 / z - 1 / b->z;
    b->x += px * scale;
    b->y += py * scale;
    b->z = z;
    board_redraw(b);
    return TRUE;
}
static gboolean drop_files(GtkDropTarget *t, const GValue *v, double x, double y, Shell *s) {
    int before = gtk_notebook_get_n_pages(GTK_NOTEBOOK(s->tabs));
    Doc *d = EQ(gtk_stack_get_visible_child_name(GTK_STACK(s->stack)), "Tabs") ? current(s) : NULL;
    GSList *list = gdk_file_list_get_files(g_value_get_boxed(v));
    int count = 0;
    for (GSList *i = list; i && count < 64; i = i->next, count++) {
        S(p) = g_file_get_path(i->data);
        if (!p)
            continue;
        if (d && d->board) {
            Board *b=d->board; graphene_point_t from=GRAPHENE_POINT_INIT(x,y),to;
            W *origin=gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(t));
            if (!origin || !gtk_widget_compute_point(origin,b->area,&from,&to)) to=GRAPHENE_POINT_INIT(40,40);
            add_card(d,p,to.x+(count%3)*235*b->z,to.y+(count/3)*204*b->z);
        }
        else
            open_path(s, p);
    }
    if (count > 1 && (!d || !d->board)) {
        Doc *last = current(s);
        gboolean same = last && (EQ(last->kind, "PDF") || EQ(last->kind, "Image"));
        for (int i = before; same && i < gtk_notebook_get_n_pages(GTK_NOTEBOOK(s->tabs)); i++) {
            Doc *t =
                g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(s->tabs), i)), "doc");
            same = EQ(last->kind, t->kind);
        }
        if (same && gtk_notebook_get_n_pages(GTK_NOTEBOOK(s->tabs)) - before > 1) {
            s->dropstart = before;
            convert(s);
            s->dropstart = -1;
        } else
            msg(s, "Drop opened • Ctrl+Shift+E to convert files");
    }
    return TRUE;
}
static void board_zoom(W *w, Board *b) {
    if (EQ(gtk_widget_get_tooltip_text(w), "Fit Space")) {
        int reserve = gtk_widget_get_visible(b->map) ? 200 : 0;
        board_fit(b, gtk_widget_get_width(b->area) - 48 - reserve,
                  gtk_widget_get_height(b->area) - 120);
        board_redraw(b);
    } else if (EQ(gtk_widget_get_tooltip_text(w), "Center")) {
        b->x = b->y = 0;
        b->z = 1;
        board_redraw(b);
    } else
        wheel(NULL, 0, EQ(gtk_widget_get_tooltip_text(w), "Zoom in") ? -1 : 1, b);
}
static W *board_toggle(W *r, const char *icon, const char *hint, Board *b) {
    W *t = gtk_toggle_button_new();
    gtk_button_set_icon_name(GTK_BUTTON(t), icon);
    gtk_widget_set_tooltip_text(t, hint);
    cl(t, "flat");
    if (b->pen)
        gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(t), GTK_TOGGLE_BUTTON(b->pen));
    APP(r, t);
    return t;
}
#include "edge_editor.h"
static void board_link_mode(W *w, Board *b) {
    b->first = NULL;
    board_redraw(b);
}
static void board_press(GtkGestureClick *g, int count, double x, double y, Board *b) {
    J *n = hit(b, x, y);
    if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->connect))) {
        board_redraw(b);
        if (!n || n == b->first) {
            b->first = NULL;
            return;
        }
        if (!b->first) {
            b->first = n;
            msg(b->d->s, "Choose the second card");
        } else if (n != b->first) {
            if (edge_edit(b,b->first,n)) {
                b->first = NULL;
                return;
            }
            checkpoint(b);
            J *edge = json_object_new_object();
            S(id) = g_uuid_string_random();
            setj(edge, "id", js(id));
            setj(edge, "fromNode", js(str(b->first, "id")));
            setj(edge, "toNode", js(str(n, "id")));
            push(field(b->root, "edges"), edge);
            b->first = NULL;
            persist(b);
            msg(b->d->s, "Connected");
        }
        return;
    }
    if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->eraser))) {
        for (int j = (int)len(b->nodes) - 1; j >= 0; j--) {
            J *obj = at(b->nodes, j);
            J *a = field(obj, "prismInk");
            gboolean match = obj == n;
            if (a)
                for (size_t k = 0; k + 1 < len(a); k += 2) {
                    double dx = x / b->z - b->x - val(obj, "x") - json_object_get_double(at(a, k)),
                           dy = y / b->z - b->y - val(obj, "y") - json_object_get_double(at(a, k + 1));
                    if (hypot(dx, dy) < 15) {
                        match = TRUE;
                        break;
                    }
                }
            if (match) {
                if (json_object_get_boolean(field(obj,"locked"))) {
                    msg(b->d->s, "Unlock this card before erasing it");
                    return;
                }
                board_select_set(b,obj,FALSE);
                board_auto_backup(b, "Before erasing card");
                checkpoint(b);
                b->first = b->item = NULL;
                J *edges = field(b->root, "edges");
                for (int k = (int)len(edges) - 1; k >= 0; k--) {
                    J *e = at(edges, k);
                    if (EQ(str(e, "fromNode"), str(obj, "id")) || EQ(str(e, "toNode"), str(obj, "id")))
                        json_object_array_del_idx(edges, k, 1);
                }
                json_object_array_del_idx(b->nodes, j, 1);
                persist(b);
                break;
            }
        }
        return;
    }
    // Shift-click toggles multi-selection for cards.
    if (count == 1 && n && (gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(g)) & GDK_SHIFT_MASK) &&
        !gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->pen)) &&
        !gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->marker))) {
        board_select_set(b, n, !board_is_selected(b, n));
        board_redraw(b);
        S(m) = F("%u cards selected", board_select_count(b));
        msg(b->d->s, m);
        gtk_gesture_set_state(GTK_GESTURE(g), GTK_EVENT_SEQUENCE_CLAIMED);
        return;
    }
    // Open badge is deliberately separate from the drag surface.
    if (count == 1 && n && (field(n, "file") || field(n, "prismSubBoard") || x / b->z - b->x - val(n,"x") >= card_width(n) - 44) &&
        y / b->z - b->y - val(n, "y") < 35 &&
        !gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->pen)) &&
        !gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->marker))) {
        gtk_gesture_set_state(GTK_GESTURE(g), GTK_EVENT_SEQUENCE_CLAIMED);
        if (x / b->z - b->x - val(n, "x") >= card_width(n) - 44)
            card_options(b, n);
        else
            card_open(b, n);
        return;
    }
    dbl(g, count, x, y, b);
}
static void links(Board *b, cairo_t *c) {
    J *edges = field(b->root, "edges");
    if (!edges || !len(edges))
        return;
    g_autoptr(GHashTable) map = g_hash_table_new(g_str_hash, g_str_equal);
    for (size_t j = 0; j < len(b->nodes); j++) {
        J *n = at(b->nodes, j);
        const char *id=str(n,"id");
        if (id) g_hash_table_insert(map, (void *)id, n);
    }
    cairo_set_line_width(c, CLAMP(2./b->z,1.,5.));
    cairo_set_line_cap(c,CAIRO_LINE_CAP_ROUND);
    cairo_set_source_rgba(c, .91, .57, .48, .9);
    for (size_t j = 0; j < len(edges); j++) {
        J *edge = at(edges, j);
        const char *fid=str(edge,"fromNode"), *tid=str(edge,"toNode");
        if (!fid || !tid) continue;
        J *from = g_hash_table_lookup(map, fid), *to = g_hash_table_lookup(map, tid);
        if (!from || !to)
            continue;
        double x = val(from, "x") + card_width(from)/2, y = val(from, "y") + card_height(from)/2,
               u = val(to, "x") + card_width(to)/2, v = val(to, "y") + card_height(to)/2;
        gboolean horizontal = fabs(u-x) > fabs(v-y);
        double dx = horizontal ? copysign(1.,u-x) : 0.;
        double dy = horizontal ? 0. : copysign(1.,v-y);
        x += dx * card_width(from)/2; u -= dx * card_width(to)/2;
        y += dy * card_height(from)/2; v -= dy * card_height(to)/2;
        double bend = CLAMP(hypot(u-x,v-y)*.45,28.,260.);
        double shift = 0;
        for (size_t k=0; k<len(edges); k++) {
            J *other = at(edges,k);
            if (EQ(str(other,"fromNode"),tid) && EQ(str(other,"toNode"),fid)) {
                shift = 28;
                break;
            }
        }
        cairo_move_to(c,x,y);
        cairo_curve_to(c,x+dx*bend-dy*shift,y+dy*bend+dx*shift,u-dx*bend-dy*shift,v-dy*bend+dx*shift,u,v);
        cairo_stroke(c);
        cairo_arc(c,x,y,3.5,0,2*G_PI);
        cairo_fill(c);
        cairo_move_to(c,u-10*dx+5*dy,v-10*dy-5*dx);
        cairo_line_to(c,u,v);
        cairo_line_to(c,u-10*dx-5*dy,v-10*dy+5*dx);
        cairo_stroke(c);
        draw_edge_label(c,str(edge,"label"),(x+u)/2-dy*shift*.75,(y+v)/2+dx*shift*.75);
    }
}
#include "collections.h"
static void board_open(Shell *s, const char *name) {
    for (int i = 0; i < gtk_notebook_get_n_pages(GTK_NOTEBOOK(s->tabs)); i++) {
        Doc *t =
            g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(s->tabs), i)), "doc");
        if (EQ(t->path, name)) {
            gtk_notebook_set_current_page(GTK_NOTEBOOK(s->tabs), i);
            page_view(s, "Tabs");
            return;
        }
    }
    Doc *d = tab(s, name, "Space");
    Board *b = d->board = g_new0(Board, 1);
    b->d = d;
    b->z = 1;
    S(json) = get(name, "{\"nodes\":[],\"edges\":[],\"prismVersion\":1}");
    b->root = json_tokener_parse(json);
    if (!b->root || !json_object_is_type(field(b->root, "nodes"), json_type_array)) {
        msg(s, "Damaged board");
        if (b->root) json_object_put(b->root);
        g_free(b);
        d->board = NULL;
        return;
    }
    b->nodes = field(b->root, "nodes");
    if (!json_object_is_type(field(b->root,"edges"),json_type_array)) setj(b->root,"edges",json_object_new_array());
    g_object_set_data_full(G_OBJECT(d->root), "board", b, board_free);
    W *o = gtk_overlay_new();
    gtk_box_remove(BOX(d->root), d->bar);
    APP(d->root, grow(o));
    W *r = d->bar = cl(pad(box(0, 1), 14), "float");
    gtk_widget_set_halign(r, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(r, GTK_ALIGN_END);
    gtk_overlay_add_overlay(GTK_OVERLAY(o), r);
    b->note = entry("New note");
    gtk_editable_set_width_chars(GTK_EDITABLE(b->note), 8);
    APP(r, wide(b->note));
    ON(b->note, "activate", add_note, b);
    btn(r, "list-add-symbolic", "Add note", add_note, b);
    btn(r, "document-open-symbolic", "Add files to Space", board_pick, b);
    btn(r, "folder-new-symbolic", "Add folder to Space", board_pick_folder, b);
    btn(r, "view-list-tree-symbolic", "New sub-board card", board_new_subboard, b);
    if (str(b->root, "parentSpace"))
        btn(r, "go-up-symbolic", "Open parent Space", board_open_parent, b);
    btn(r, "edit-select-all-symbolic", "Multi-selection tools", board_selection_dialog, b);
    b->pen = board_toggle(r, "document-edit-symbolic", "Pen", b);
    b->marker = board_toggle(r, "format-text-underline-symbolic", "Highlighter", b);
    b->eraser = board_toggle(r, "edit-clear-symbolic", "Erase stroke or card", b);
    b->connect = board_toggle(r, "insert-link-symbolic", "Connect two cards • repeat to edit the label or remove", b);
    W *move = board_toggle(r, "input-mouse-symbolic", "Pan and move", b);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(move), TRUE);
    btn(r, "edit-undo-symbolic", "Undo", history, b);
    btn(r, "edit-redo-symbolic", "Redo", history, b);
    cmd(r, s, "folder-download-symbolic", "Place shelf", "Place shelf");
    W *z = pad(cl(box(1, 5), "float"), 12);
    gtk_widget_set_halign(z, GTK_ALIGN_END);
    gtk_widget_set_valign(z, GTK_ALIGN_START);
    gtk_overlay_add_overlay(GTK_OVERLAY(o), z);
    W *controls = box(0, 1);
    APP(z, controls);
    btn(controls, "zoom-out-symbolic", "Zoom out", board_zoom, b);
    btn(controls, "zoom-original-symbolic", "Center", board_zoom, b);
    btn(controls, "zoom-in-symbolic", "Zoom in", board_zoom, b);
    btn(controls, "zoom-fit-best-symbolic", "Fit Space", board_zoom, b);
    collection_button(controls,b);
    btn(controls,"document-save-symbolic","Save or replace local board snapshot",board_snapshot,b);
    W *restore = btn(controls,"document-revert-symbolic","Restore board snapshot (undoable)",board_snapshot,b);
    g_object_set_data(G_OBJECT(restore),"restore",b);
    btn(controls,"document-open-recent-symbolic","Space recovery history",board_recovery_dialog,b);
    btn(controls,"document-save-as-symbolic","Export Space with linked files",board_bundle,b);
    btn(controls, "view-grid-symbolic", "Toggle minimap", board_map_toggle, b);
    b->map = gtk_drawing_area_new();
    gtk_widget_set_size_request(b->map, 164, 105);
    gtk_widget_set_tooltip_text(b->map, "Click to center this part of the Space");
    gtk_widget_set_cursor_from_name(b->map, "crosshair");
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(b->map), board_map_draw, b, NULL);
    GtkGesture *navigate = gtk_gesture_click_new();
    ON(navigate, "pressed", board_map_click, b);
    gtk_widget_add_controller(b->map, GTK_EVENT_CONTROLLER(navigate));
    APP(z, b->map);
    g_object_set_data(G_OBJECT(r), "zoom", z);
    W *a = b->area = gtk_drawing_area_new();
    gtk_overlay_set_child(GTK_OVERLAY(o), grow(a));
    ON(a, "resize", board_map_resize, b);
    GtkEventController *hover = gtk_event_controller_motion_new();
    ON(hover, "motion", board_hover, b);
    gtk_widget_add_controller(a, hover);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(a), paint_board, b, NULL);
    ON(b->connect,"toggled",board_link_mode,b);
    persist(b);
    GtkGesture *g = gtk_gesture_drag_new();
    ON(g, "drag-begin", drag_begin, b);
    ON(g, "drag-update", drag_update, b);
    ON(g, "drag-end", drag_end, b);
    gtk_widget_add_controller(a, GTK_EVENT_CONTROLLER(g));
    g = gtk_gesture_click_new();
    ON(g, "pressed", board_press, b);
    gtk_widget_add_controller(a, GTK_EVENT_CONTROLLER(g));
    GtkEventController *c = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES);
    ON(c, "scroll", wheel, b);
    gtk_widget_add_controller(a, c);
    msg(s, "Drag to pan   /   Scroll to zoom   /   ••• for card options and page links");
}
