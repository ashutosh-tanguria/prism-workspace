static int choice(W *w) { return gtk_drop_down_get_selected(GTK_DROP_DOWN(w)); }
static void ink_store(Ink *i) {
    if (!put(i->key, encode(i->lines)))
        msg(i->d->s, "Could not save annotations");
    flow_ink_sync(i);
    gtk_widget_queue_draw(i->layer);
}
// A single bounded queue per direction spans all pages and both reader modes.
// Store key and JSON together so entries never borrow an evictable leaf.
static void ink_record(GQueue *q, Ink *i, const char *data) {
    gsize n = strlen(i->key) + 1, size = n + strlen(data) + 1;
    if (size > 8388608) {
        g_queue_clear_full(q, g_free);
        return;
    }
    char *entry = g_malloc(size);
    memcpy(entry, i->key, n);
    memcpy(entry + n, data, size - n);
    g_queue_push_head(q, entry);
    gsize bytes = 0;
    int count = 0;
    for (GList *l = q->head; l; l = l->next) {
        char *key = l->data;
        gsize offset = strlen(key) + 1;
        bytes += offset + strlen(key + offset) + 1;
        if (++count > 24 || bytes > 8388608) {
            while (q->length >= count)
                g_free(g_queue_pop_tail(q));
            break;
        }
    }
}
static GList *ink_find(GQueue *q, const char *key) {
    for (GList *l = q->head; l; l = l->next)
        if (EQ((char *)l->data, key))
            return l;
    return NULL;
}
static void ink_commit(Ink *i) {
    if (!EQ(i->before, encode(i->lines))) {
        ink_record(&i->undo, i, i->before);
        GList *l;
        while ((l = ink_find(&i->redo, i->key))) {
            g_free(l->data);
            g_queue_delete_link(&i->redo, l);
        }
        ink_store(i);
    }
    g_clear_pointer(&i->before, g_free);
}
static void ink_cancel(GtkGesture *gesture, GdkEventSequence *seq, Ink *i) {
    if (!i->dragging)
        return;
    i->dragging = FALSE;
    i->active = NULL;
    json_object_put(i->lines);
    i->lines = json_tokener_parse(i->before);
    g_clear_pointer(&i->before, g_free);
    flow_ink_sync(i);
    gtk_widget_queue_draw(i->layer);
}
static void ink_history(W *w, Ink *i) {
    if (i->dragging || !i->lines)
        return;
    gboolean redo = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "redo"));
    GQueue *q = redo ? &i->redo : &i->undo;
    GList *l = ink_find(q, i->key);
    if (!l)
        return;
    S(entry) = l->data;
    g_queue_delete_link(q, l);
    ink_record(redo ? &i->undo : &i->redo, i, encode(i->lines));
    json_object_put(i->lines);
    i->lines = json_tokener_parse(entry + strlen(entry) + 1);
    ink_store(i);
}
static int ink_hit(Ink *i, double x, double y) {
    double r = choice(i->tool) == ERASE ? gtk_range_get_value(GTK_RANGE(i->radius)) : 12;
    for (int k = (int)len(i->lines) - 1; k >= 0; k--) {
        J *l = at(i->lines, k);
        if (attr(l, "plane", 0) != choice(i->plane))
            continue;
        double a = coord(l, 1) * i->w + i->x, b = coord(l, 2) * i->h + i->y;
        for (size_t j = 1; j + 1 < len(l); j += 2) {
            double u = coord(l, j) * i->w + i->x, v = coord(l, j + 1) * i->h + i->y, dx = u - a,
                   dy = v - b;
            int t = attr(l, "tool", 0);
            if ((t == RECT || t == OVAL) && x >= MIN(a, u) && x <= MAX(a, u) && y >= MIN(b, v) &&
                y <= MAX(b, v))
                return k;
            double f = CLAMP(((x - a) * dx + (y - b) * dy) / MAX(.001, dx * dx + dy * dy), 0, 1);
            if (hypot(x - a - dx * f, y - b - dy * f) <= r)
                return k;
            a = u;
            b = v;
        }
    }
    return -1;
}
static void ink_update(GtkGestureDrag *g, double dx, double dy, Ink *i) {
    if (!i->dragging || !i->w || !i->h)
        return;
    double x = i->sx + dx, y = i->sy + dy;
    if (i->moving >= 0) {
        J *l = at(i->lines, i->moving);
        for (size_t j = 1; j + 1 < len(l); j += 2) {
            json_object_array_put_idx(l, j, jd(coord(l, j) + (dx - i->left) / i->w));
            json_object_array_put_idx(l, j + 1, jd(coord(l, j + 1) + (dy - i->top) / i->h));
        }
        i->left = dx;
        i->top = dy;
    } else if (!i->active) {
        int k = ink_hit(i, x, y);
        if (k >= 0)
            json_object_array_del_idx(i->lines, k, 1);
    } else {
        J *l = i->active;
        int t = attr(l, "tool", 0);
        if (t >= UNDER && t != LASSO && len(l) > 3)
            json_object_array_del_idx(l, 3, 2);
        if (len(l) < 32769) {
            push(l, jd((x - i->x) / i->w));
            push(l, jd((y - i->y) / i->h));
        }
    }
    gtk_widget_queue_draw(i->layer);
}
static void ink_start(GtkGestureDrag *g, double x, double y, Ink *i) {
    if (!i->lines || !i->w || !i->h || i->dragging || x < i->x || x > i->x + i->w || y < i->y ||
        y > i->y + i->h)
        return;
    int t = choice(i->tool);
    i->moving = t == PICK ? ink_hit(i, x, y) : -1;
    if (t == PICK && i->moving < 0)
        return;
    if ((t == COMMENT || t == STICKY) && !*TXT(i->note)) {
        gtk_widget_grab_focus(i->note);
        return;
    }
    if (t != PICK && t != ERASE && (len(i->lines) >= 4096 || strlen(encode(i->lines)) > 8388608)) {
        msg(i->d->s, "Annotation limit reached");
        return;
    }
    i->before = g_strdup(encode(i->lines));
    i->dragging = TRUE;
    i->sx = x;
    i->sy = y;
    i->left = i->top = 0;
    if (t != PICK && t != ERASE) {
        J *m = json_object_new_object();
        json_object_object_add(m, "tool", jd(t));
        json_object_object_add(m, "plane", jd(choice(i->plane)));
        json_object_object_add(m, "color", jd(choice(i->color)));
        json_object_object_add(m, "width", jd(gtk_range_get_value(GTK_RANGE(i->width))));
        json_object_object_add(m, "opacity", jd(gtk_range_get_value(GTK_RANGE(i->opacity))));
        json_object_object_add(m, "fill", jd(gtk_check_button_get_active(GTK_CHECK_BUTTON(i->fill))));
        if (t == COMMENT || t == STICKY)
            json_object_object_add(m, "note", json_object_new_string(TXT(i->note)));
        i->active = json_object_new_array();
        push(i->active, m);
        push(i->lines, i->active);
    }
    ink_update(g, 0, 0, i);
}
static void ink_end(GtkGestureDrag *g, double x, double y, Ink *i) {
    if (!i->dragging)
        return;
    ink_update(g, x, y, i);
    if (i->active && attr(i->active, "tool", 0) == LASSO) {
        J *l = i->active;
        cairo_surface_t *s = cairo_recording_surface_create(CAIRO_CONTENT_ALPHA, NULL);
        cairo_t *c = cairo_create(s);
        for (size_t j = 1; j + 1 < len(l); j += 2)
            cairo_line_to(c, coord(l, j) * i->w, coord(l, j + 1) * i->h);
        cairo_close_path(c);
        json_object_array_del_idx(i->lines, len(i->lines) - 1, 1);
        for (int k = (int)len(i->lines) - 1; k >= 0; k--) {
            J *a = at(i->lines, k);
            if (attr(a, "plane", 0) == choice(i->plane) &&
                cairo_in_fill(c, coord(a, 1) * i->w, coord(a, 2) * i->h))
                json_object_array_del_idx(i->lines, k, 1);
        }
        cairo_destroy(c);
        cairo_surface_destroy(s);
    }
    i->dragging = FALSE;
    i->active = NULL;
    ink_commit(i);
}
static void palette_toggle(W *w, Ink *i) {

    gboolean show = !gtk_widget_get_visible(i->palette);
    if (!show) ink_cancel(NULL, NULL, i);
    gtk_widget_set_visible(i->palette, show);
    gtk_widget_set_can_target(i->layer, show);
    gtk_widget_set_cursor_from_name(i->layer, show ? "crosshair" : "default");
}
static void palette_tool(W *w, GParamSpec *p, Ink *i) {
    int t = choice(w);
    gtk_widget_set_visible(i->note, t == COMMENT || t == STICKY);
    gtk_widget_set_visible(i->fill, t == RECT || t == OVAL);
    gtk_widget_set_visible(gtk_widget_get_parent(i->radius), t == ERASE);
    gtk_widget_set_visible(i->color, t != ERASE && t != PICK);
    if (t == MARK)
        gtk_drop_down_set_selected(GTK_DROP_DOWN(i->color), 1);
    else if (t == PEN)
        gtk_drop_down_set_selected(GTK_DROP_DOWN(i->color), 0);
}
static void quick_tool(W *w, Ink *i) {
    gtk_drop_down_set_selected(GTK_DROP_DOWN(i->tool),
                               GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "tool")));
}
static void palette_position(Ink *i, int dock, int y) {
    W *b = i->palette;
    gtk_widget_set_halign(b, dock ? GTK_ALIGN_END : GTK_ALIGN_START);
    gtk_widget_set_margin_top(b, CLAMP(y, 8,
                                       MAX(8, gtk_widget_get_height(gtk_widget_get_parent(b)) -
                                                  gtk_widget_get_height(b) - 12)));
    num("ink-right", dock);
    num("ink-y", gtk_widget_get_margin_top(b));
}
static void dock_palette(W *w, Ink *i) {
    palette_position(i, !pref("ink-right", 1), pref("ink-y", 20));
}
static void turn_palette(W *w, Ink *i) {
    gboolean vertical = !pref("ink-vertical", 1);
    num("ink-vertical", vertical);
    gtk_orientable_set_orientation(GTK_ORIENTABLE(i->palette),
                                   vertical ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL);
    palette_position(i, pref("ink-right", 1), 12);
}
static void move_palette(GtkGestureDrag *g, double x, double y, Ink *i) {
    int dock = pref("ink-right", 1);
    palette_position(i, x > 80 ? 1 : x < -80 ? 0 : dock, pref("ink-y", 20) + (int)y);
}
static W *ink_scale(W *b, const char *t, int min, int max, int initial) {
    W *r = box(0, 6);
    APP(b, r);
    APP(r, label(t));
    W *w = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, min, max, 1);
    APP(r, wide(w));
    gtk_range_set_value(GTK_RANGE(w), initial);
    return w;
}
static W *ink_frame(Doc *d) {
    Ink *i = d->ink;
    W *o = gtk_overlay_new();
    gtk_overlay_set_child(GTK_OVERLAY(o), d->scroll);
    W *b = i->palette = cl(pad(box(pref("ink-vertical", 1), 2), 12), "float");
    gtk_overlay_add_overlay(GTK_OVERLAY(o), b);
    gtk_widget_set_halign(b, pref("ink-right", 1) ? GTK_ALIGN_END : GTK_ALIGN_START);
    gtk_widget_set_valign(b, GTK_ALIGN_START);
    gtk_widget_set_margin_top(b, CLAMP(pref("ink-y", 20), 8, 400));
    W *handle = gtk_image_new_from_icon_name("list-drag-handle-symbolic");
    APP(b, handle);
    gtk_widget_set_tooltip_text(handle, "Drag to reposition or dock");
    gtk_widget_set_cursor_from_name(handle, "move");
    GtkGesture *g = gtk_gesture_drag_new();
    ON(g, "drag-end", move_palette, i);
    gtk_widget_add_controller(handle, GTK_EVENT_CONTROLLER(g));
    for (int j = 0; j < 3; j++) {
        int t = (int[]){PEN, MARK, COMMENT}[j];
        W *w = btn(b,
                   ((const char *[]){"document-edit-symbolic", "format-text-underline-symbolic",
                                     "insert-text-symbolic"})[j],
                   ink_tools[t], quick_tool, i);
        g_object_set_data(G_OBJECT(w), "tool", GINT_TO_POINTER(t));
    }
    APP(b, i->tool = gtk_drop_down_new_from_strings(ink_tools));
    gtk_drop_down_set_selected(GTK_DROP_DOWN(i->tool), PEN);
    APP(b, i->note = entry("Comment text"));
    gtk_entry_set_max_length(GTK_ENTRY(i->note), 240);
    W *m = gtk_menu_button_new();
    APP(b, m);
    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(m), "emblem-system-symbolic");
    gtk_widget_set_tooltip_text(m, "Ink, layer and docking");
    W *pop = gtk_popover_new(), *opts = pad(box(1, 6), 8);
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(m), pop);
    gtk_popover_set_child(GTK_POPOVER(pop), opts);
    APP(opts, i->color = gtk_drop_down_new_from_strings(
                  (const char *[]){"Coral", "Gold", "Sky", "Jade", "Violet", "Black", "White", NULL}));
    i->width = ink_scale(opts, "Width", 1, 16, 4);
    i->opacity = ink_scale(opts, "Opacity", 10, 100, 100);
    i->radius = ink_scale(opts, "Eraser", 4, 60, 18);
    APP(opts, i->fill = gtk_check_button_new_with_label("Fill shape"));
    APP(opts, i->plane = gtk_drop_down_new_from_strings((const char *[]){"Layer 1", "Layer 2", NULL}));
    btn(opts, NULL, "Switch dock side", dock_palette, i);
    btn(opts, NULL, "Horizontal / vertical", turn_palette, i);
    ON(i->tool, "notify::selected", palette_tool, i);
    palette_tool(i->tool, NULL, i);
    btn(b, "edit-undo-symbolic", "Undo annotation", ink_history, i);
    W *redo = btn(b, "edit-redo-symbolic", "Redo annotation", ink_history, i);
    g_object_set_data(G_OBJECT(redo), "redo", GINT_TO_POINTER(1));
    btn(b, "window-close-symbolic", "Finish • Escape", palette_toggle, i);
    gtk_widget_hide(b);
    return o;
}
static W *ink_overlay(Doc *d) {
    Ink *i = g_new0(Ink, 1);
    d->ink = i;
    i->d = d;
    i->layer = gtk_drawing_area_new();
    W *o = gtk_overlay_new();
    gtk_overlay_set_child(GTK_OVERLAY(o), d->pic);
    gtk_overlay_add_overlay(GTK_OVERLAY(o), i->layer);
    g_object_set_data_full(G_OBJECT(o), "ink", i, ink_release);
    gtk_widget_set_can_target(i->layer, FALSE);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(i->layer), ink_draw, i, NULL);
    GtkGesture *g = gtk_gesture_drag_new();
    ON(g, "drag-begin", ink_start, i);
    ON(g, "drag-update", ink_update, i);
    ON(g, "cancel", ink_cancel, i);
    ON(g, "drag-end", ink_end, i);
    gtk_widget_add_controller(i->layer, GTK_EVENT_CONTROLLER(g));
    btn(d->bar, "document-edit-symbolic", "Annotate • Ctrl+Shift+A", palette_toggle, i);
    return o;
}
