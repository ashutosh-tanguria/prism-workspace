// Strokes use normalized source coordinates so fit and zoom need no resampling.
typedef struct {
    Doc *d;
    W *layer;
    J *lines, *active;
    double x, y, w, h, sx, sy;
    char *key;
} Ink;
static void ink_release(void *p) {
    Ink *i = p;
    if (i->lines)
        json_object_put(i->lines);
    g_free(i->key);
    g_free(i);
}
static void ink_read(Doc *d) {
    Ink *i = d->ink;
    if (!i)
        return;
    GStatBuf st;
    if (g_stat(d->path, &st))
        return;
    g_free(i->key);
    i->key = F("ink:%s:%ld:%ld:%d", d->path, (long)st.st_size, (long)st.st_mtime, d->number);
    S(data) = get(i->key, "[]");
    if (i->lines)
        json_object_put(i->lines);
    i->lines = json_tokener_parse(data);
    i->active = NULL;
    gtk_widget_queue_draw(i->layer);
}
static void ink_draw(GtkDrawingArea *area, cairo_t *c, int w, int h, void *data) {
    Ink *i = data;
    GdkPaintable *p = gtk_picture_get_paintable(GTK_PICTURE(i->d->pic));
    if (!p || !i->lines)
        return;
    double ratio = gdk_paintable_get_intrinsic_aspect_ratio(p);
    if (ratio <= 0)
        return;
    i->w = MIN(w, h * ratio);
    i->h = i->w / ratio;
    i->x = (w - i->w) / 2;
    i->y = (h - i->h) / 2;
    cairo_rectangle(c, i->x, i->y, i->w, i->h);
    cairo_clip(c);
    cairo_set_line_join(c, CAIRO_LINE_JOIN_ROUND);
    cairo_set_line_cap(c, CAIRO_LINE_CAP_ROUND);
    for (size_t k = 0; k < len(i->lines); k++) {
        J *l = at(i->lines, k);
        int hi = json_object_get_int(at(l, 0));
        cairo_set_line_width(c, MAX(1, i->w * (hi ? .024 : .004)));
        if (hi)
            cairo_set_source_rgba(c, 1, .79, .08, .44);
        else
            cairo_set_source_rgb(c, .93, .2, .26);
        for (size_t j = 1; j + 1 < len(l); j += 2)
            cairo_line_to(c, i->x + i->w * json_object_get_double(at(l, j)),
                          i->y + i->h * json_object_get_double(at(l, j + 1)));
        cairo_stroke(c);
    }
}
static void ink_update(GtkGestureDrag *g, double dx, double dy, Ink *i) {
    if (!i->active || !i->w || !i->h)
        return;
    push(i->active, jd((i->sx + dx - i->x) / i->w));
    push(i->active, jd((i->sy + dy - i->y) / i->h));
    gtk_widget_queue_draw(i->layer);
}
static void ink_start(GtkGestureDrag *g, double x, double y, Ink *i) {
    if (!i->lines || !i->w)
        return;
    i->sx = x;
    i->sy = y;
    i->active = json_object_new_array();
    push(i->active,
         json_object_new_int(GPOINTER_TO_INT(g_object_get_data(G_OBJECT(i->layer), "marker"))));
    push(i->lines, i->active);
    ink_update(g, 0, 0, i);
}
static void ink_end(GtkGestureDrag *g, double x, double y, Ink *i) {
    if (i->active) {
        ink_update(g, x, y, i);
        put(i->key, encode(i->lines));
        i->active = NULL;
    }
}
static void ink_toggle(W *w, Ink *i) {
    gboolean a = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w));
    gtk_widget_set_can_target(i->layer, a);
    gtk_widget_set_cursor_from_name(i->layer, a ? "crosshair" : "default");
}
static void ink_marker(W *w, Ink *i) {
    g_object_set_data(G_OBJECT(i->layer), "marker",
                      GINT_TO_POINTER(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w))));
}
static void ink_undo(W *w, Ink *i) {
    if (i->lines && len(i->lines) && !i->active) {
        json_object_array_del_idx(i->lines, len(i->lines) - 1, 1);
        put(i->key, encode(i->lines));
        gtk_widget_queue_draw(i->layer);
    }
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
    ON(g, "drag-end", ink_end, i);
    gtk_widget_add_controller(i->layer, GTK_EVENT_CONTROLLER(g));
    W *w = gtk_toggle_button_new_with_label("Draw");
    APP(d->bar, w);
    ON(w, "toggled", ink_toggle, i);
    W *m = gtk_toggle_button_new();
    gtk_button_set_icon_name(GTK_BUTTON(m), "format-text-underline-symbolic");
    gtk_widget_set_tooltip_text(m, "Highlighter • enable Draw first");
    APP(d->bar, m);
    ON(m, "toggled", ink_marker, i);
    btn(d->bar, "edit-undo-symbolic", "Undo stroke", ink_undo, i);
    return o;
}
