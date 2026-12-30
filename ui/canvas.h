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
    Doc *d;
    J *root, *nodes, *item;
    double x, y, z, ox, oy;
    W *area, *note, *pen, *eraser, *connect, *marker;
    J *first;
    GQueue undo, redo;
} Board;
static void board_free(void *p) {
    Board *b = p;
    json_object_put(b->root);
    g_queue_clear_full(&b->undo, g_free);
    g_queue_clear_full(&b->redo, g_free);
    g_free(b);
}
static void persist(Board *b) {
    if (!put(b->d->path, encode(b->root)))
        msg(b->d->s, "Board save failed • check available storage");
    gtk_widget_queue_draw(b->area);
}
static void checkpoint(Board *b) {
    g_queue_push_head(&b->undo, g_strdup(encode(b->root)));
    if (b->undo.length > 32)
        g_free(g_queue_pop_tail(&b->undo));
    g_queue_clear_full(&b->redo, g_free);
}
static void history(W *w, Board *b) {
    gboolean undo = EQ(gtk_widget_get_tooltip_text(w), "Undo");
    GQueue *q = undo ? &b->undo : &b->redo;
    S(t) = g_queue_pop_head(q);
    if (!t)
        return;
    g_queue_push_head(undo ? &b->redo : &b->undo, g_strdup(encode(b->root)));
    json_object_put(b->root);
    b->root = json_tokener_parse(t);
    b->nodes = field(b->root, "nodes");
    b->first = b->item = NULL;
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
    setj(n, "height", jd(112));
    setj(n, "type", js(p ? "file" : "text"));
    if (p)
        setj(n, "file", js(p));
    else
        setj(n, "text", js(TXT(b->note)));
    push(b->nodes, n);
    persist(b);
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
static void links(Board *, cairo_t *);
static void paint_board(GtkDrawingArea *a, cairo_t *c, int w, int h, void *data) {
    Board *b = data;
    double z = b->z;
    gboolean dark = pref("board-dark", active.dark);
    GdkRGBA bg;
    gdk_rgba_parse(&bg, dark ? (active.dark ? active.base : "#1b1726") : "#faf6f3");
    gdk_cairo_set_source_rgba(c, &bg);
    cairo_paint(c);
    double gap = MAX(12, 24 * z);
    cairo_set_source_rgba(c, .71, .51, .49, pref("dots", 1) ? .42 : 0);
    for (double i = fmod(b->x * z, gap); i < w; i += gap)
        for (double j = fmod(b->y * z, gap); j < h; j += gap)
            cairo_rectangle(c, i, j, 1.5, 1.5);
    cairo_fill(c);
    cairo_scale(c, z, z);
    cairo_translate(c, b->x, b->y);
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
        if (x + b->x + 215 < 0 || y + b->y + 112 < 0 || x + b->x > w / z || y + b->y > h / z)
            continue;
        const char *f = str(n, "file");
        rounded(c, x, y + 4, 215, 112);
        cairo_set_source_rgba(c, .12, .15, .28, .09);
        cairo_fill(c);
        rounded(c, x, y, 215, 112);
        if (dark) {
            cairo_set_source_rgb(c, f ? .22 : .36, f ? .16 : .21, f ? .21 : .24);
        } else
            cairo_set_source_rgb(c, f ? .99 : 1, f ? .99 : .93, f ? .99 : .81);
        cairo_fill_preserve(c);
        cairo_set_source_rgba(c, .88, .55, .53, .38);
        cairo_stroke(c);
        if (z < .28)
            continue;
        S(name) = f ? g_path_get_basename(f) : g_strdup(str(n, "text"));
        g_autoptr(PangoLayout) l = pango_cairo_create_layout(c);
        pango_layout_set_font_description(
            l, gtk_widget_get_pango_context(GTK_WIDGET(a))
                   ? pango_context_get_font_description(gtk_widget_get_pango_context(GTK_WIDGET(a)))
                   : NULL);
        pango_layout_set_width(l, 182 * PANGO_SCALE);
        pango_layout_set_height(l, 54 * PANGO_SCALE);
        pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
        if (dark)
            cairo_set_source_rgb(c, 1, .73, .62);
        else
            cairo_set_source_rgb(c, .53, .24, .31);
        cairo_move_to(c, x + 16, y + 13);
        pango_layout_set_text(l, f ? "Linked file" : "Note", -1);
        pango_cairo_show_layout(c, l);
        if (dark)
            cairo_set_source_rgb(c, .99, .94, .91);
        else
            cairo_set_source_rgb(c, .16, .10, .15);
        cairo_move_to(c, x + 16, y + 42);
        pango_layout_set_text(l, name, -1);
        pango_cairo_show_layout(c, l);
    }
}
static J *hit(Board *b, double x, double y) {
    x = x / b->z - b->x;
    y = y / b->z - b->y;
    for (int i = (int)len(b->nodes) - 1; i >= 0; i--) {
        J *n = at(b->nodes, i);
        double a = x - val(n, "x"), c = y - val(n, "y");
        if (!field(n, "prismInk") && a >= 0 && c >= 0 && a <= 215 && c <= 112)
            return n;
    }
    return NULL;
}
static void drag_begin(GtkGestureDrag *g, double x, double y, Board *b) {
    if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->connect)) ||
        gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->eraser))) {
        gtk_gesture_set_state(GTK_GESTURE(g), GTK_EVENT_SEQUENCE_DENIED);
        return;
    }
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
    if (b->item) {
        checkpoint(b);
        b->ox = val(b->item, "x");
        b->oy = val(b->item, "y");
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
        } else {
            setj(b->item, "x", jd(b->ox + x));
            setj(b->item, "y", jd(b->oy + y));
        }
    } else {
        b->x = b->ox + x;
        b->y = b->oy + y;
    }
    gtk_widget_queue_draw(b->area);
}
static void drag_end(GtkGestureDrag *g, double x, double y, Board *b) {
    if (b->item)
        persist(b);
    b->item = NULL;
}
static void dbl(GtkGestureClick *g, int count, double x, double y, Board *b) {
    if (count != 2)
        return;
    J *n = hit(b, x, y);
    if (n && field(n, "file"))
        open_path(b->d->s, str(n, "file"));
}
static gboolean wheel(GtkEventControllerScroll *c, double dx, double dy, Board *b) {
    double z = CLAMP(b->z * exp(-dy * .12), .12, 5);
    double scale = (1 / z - 1 / b->z) / 2;
    b->x += gtk_widget_get_width(b->area) * scale;
    b->y += gtk_widget_get_height(b->area) * scale;
    b->z = z;
    gtk_widget_queue_draw(b->area);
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
        if (d && d->board)
            add_card(d, p, x + count * 24, y + count * 40);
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
    if (EQ(gtk_widget_get_tooltip_text(w), "Center")) {
        b->x = b->y = 0;
        b->z = 1;
        gtk_widget_queue_draw(b->area);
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
static void board_press(GtkGestureClick *g, int count, double x, double y, Board *b) {
    J *n = hit(b, x, y);
    if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->connect))) {
        if (!n)
            return;
        if (!b->first) {
            b->first = n;
            msg(b->d->s, "Choose the second card");
        } else if (n != b->first) {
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
    dbl(g, count, x, y, b);
}
static void links(Board *b, cairo_t *c) {
    J *edges = field(b->root, "edges");
    if (!edges || !len(edges))
        return;
    g_autoptr(GHashTable) map = g_hash_table_new(g_str_hash, g_str_equal);
    for (size_t j = 0; j < len(b->nodes); j++) {
        J *n = at(b->nodes, j);
        g_hash_table_insert(map, (void *)str(n, "id"), n);
    }
    cairo_set_line_width(c, 2.2);
    cairo_set_source_rgba(c, .91, .57, .48, .9);
    for (size_t j = 0; j < len(edges); j++) {
        J *edge = at(edges, j);
        J *from = g_hash_table_lookup(map, str(edge, "fromNode")),
          *to = g_hash_table_lookup(map, str(edge, "toNode"));
        if (!from || !to)
            continue;
        double x = val(from, "x") + 107, y = val(from, "y") + 56, u = val(to, "x") + 107,
               v = val(to, "y") + 56;
        cairo_move_to(c, x, y);
        cairo_curve_to(c, (x + u) / 2, y, (x + u) / 2, v, u, v);
        cairo_stroke(c);
    }
}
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
        g_free(b);
        d->board = NULL;
        return;
    }
    b->nodes = field(b->root, "nodes");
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
    b->pen = board_toggle(r, "document-edit-symbolic", "Pen", b);
    b->marker = board_toggle(r, "format-text-underline-symbolic", "Highlighter", b);
    b->eraser = board_toggle(r, "edit-clear-symbolic", "Erase stroke or card", b);
    b->connect = board_toggle(r, "insert-link-symbolic", "Connect two cards", b);
    W *move = board_toggle(r, "input-mouse-symbolic", "Pan and move", b);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(move), TRUE);
    btn(r, "edit-undo-symbolic", "Undo", history, b);
    btn(r, "edit-redo-symbolic", "Redo", history, b);
    cmd(r, s, "folder-download-symbolic", "Place shelf", "Place shelf");
    W *z = pad(cl(box(0, 1), "float"), 12);
    gtk_widget_set_halign(z, GTK_ALIGN_END);
    gtk_widget_set_valign(z, GTK_ALIGN_START);
    gtk_overlay_add_overlay(GTK_OVERLAY(o), z);
    btn(z, "zoom-out-symbolic", "Zoom out", board_zoom, b);
    btn(z, "zoom-fit-best-symbolic", "Center", board_zoom, b);
    btn(z, "zoom-in-symbolic", "Zoom in", board_zoom, b);
    g_object_set_data(G_OBJECT(r), "zoom", z);
    W *a = b->area = gtk_drawing_area_new();
    gtk_overlay_set_child(GTK_OVERLAY(o), grow(a));
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(a), paint_board, b, NULL);
    persist(b);
    GtkGesture *g = gtk_gesture_drag_new();
    ON(g, "drag-begin", drag_begin, b);
    ON(g, "drag-update", drag_update, b);
    ON(g, "drag-end", drag_end, b);
    gtk_widget_add_controller(a, GTK_EVENT_CONTROLLER(g));
    g = gtk_gesture_click_new();
    ON(g, "pressed", board_press, b);
    gtk_widget_add_controller(a, GTK_EVENT_CONTROLLER(g));
    GtkEventController *c = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_VERTICAL);
    ON(c, "scroll", wheel, b);
    gtk_widget_add_controller(a, c);
    msg(s, "Drag to pan   /   Scroll to zoom   /   Double-click a link to open");
}
