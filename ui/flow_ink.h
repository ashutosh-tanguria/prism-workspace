// Use the same centered, aspect-preserving rectangle as flow_draw, including
// letterboxing while a preview is replaced with a high-resolution surface.
static Leaf *flow_ink_target(Flow *f, Ink *ink, double x, double y) {
    if (!f->offsets || !f->columns || !f->rows)
        return NULL;
    int row = prism_row_at(f->offsets, f->rows, y + f->y);
    double cell = MAX(1., (f->width - 16.) / f->columns) * f->d->zoom;
    for (int col = 0; col < f->columns; col++) {
        int page = row * f->columns + col + 1;
        Leaf *leaf = flow_leaf(f, page, FALSE);
        if (!leaf || !leaf->image || !leaf->lines)
            continue;
        double h = flow_height(f, page), w = h * flow_ratio(f, page);
        double iw = cairo_image_surface_get_width(leaf->image);
        double ih = cairo_image_surface_get_height(leaf->image);
        double scale = MIN(w / iw, h / ih);
        double left = (f->width - cell * f->columns) / 2 + col * cell + f->pan + (cell - iw * scale) / 2;
        double top = flow_top(f, page) + (h - ih * scale) / 2;
        if (x < left || x > left + iw * scale || y < top || y > top + ih * scale)
            continue;
        ink->x = left;
        ink->y = top;
        ink->w = iw * scale;
        ink->h = ih * scale;
        return leaf;
    }
    return NULL;
}
static void flow_ink_sync(Ink *ink) {
    Flow *f = ink->d->flow;
    if (!f || !ink->flow_page || !f->columns)
        return;
    Leaf *leaf = flow_leaf(f, ink->flow_page, FALSE);
    if (leaf && leaf->lines != ink->lines) {
        if (leaf->lines)
            json_object_put(leaf->lines);
        leaf->lines = json_object_get(ink->lines);
    }
    gtk_widget_queue_draw(f->area);
}
static gboolean flow_select_start(Flow *, double, double);
static gboolean flow_select_drag(Flow *, double, double, gboolean);
static void flow_actions(Flow *, W *);
static gboolean flow_bind_ink(Flow *f, Leaf *leaf) {
    Ink *ink = f->d->ink;
    if (!leaf || !leaf->lines || ink->dragging) return FALSE;
    if (ink->flow_page != leaf->number) {
        GStatBuf st;
        if (g_stat(f->d->path, &st))
            return FALSE;
        g_free(ink->key);
        ink->key = F("ink:%s:%ld:%ld:%d", f->d->path, (long)st.st_size, (long)st.st_mtime, leaf->number);
        if (ink->lines)
            json_object_put(ink->lines);
        ink->lines = json_object_get(leaf->lines);
        ink->flow_page = leaf->number;
    }
    return TRUE;
}
static void flow_palette(Flow *f, W *frame) {
    Ink *ink = f->d->ink;
    W *palette = ink->palette;
    W *parent = gtk_widget_get_parent(palette);
    if (parent == frame)
        return;
    ink_cancel(NULL, NULL, ink);
    g_object_ref(palette);
    gtk_overlay_remove_overlay(GTK_OVERLAY(parent), palette);
    gtk_overlay_add_overlay(GTK_OVERLAY(frame), palette);
    g_object_unref(palette);
    ink->flow_page = 0;
    flow_actions(f, frame);
}
static void flow_press(GtkGestureDrag *gesture, double x, double y, Flow *f) {
    flow_stop_scroll(f);
    f->start = f->y;
    f->pan_start = f->pan;
    Ink *ink = f->d->ink;
    if (f->pinching || ink->dragging) return;
    if (!gtk_widget_get_visible(ink->palette)) {
        flow_select_start(f, x, y);
        return;
    }
    Leaf *leaf = flow_ink_target(f, ink, x, y);
    if (!leaf)
        return;
    if (!flow_bind_ink(f, leaf)) return;
    ink_start(gesture, x, y, ink);
    gtk_widget_queue_draw(f->area);
}
static void flow_drag(GtkGestureDrag *gesture, double dx, double dy, Flow *f) {
    Ink *ink = f->d->ink;
    if (ink->dragging) {
        ink_update(gesture, dx, dy, ink);
        gtk_widget_queue_draw(f->area);
    } else if (!f->pinching && !gtk_widget_get_visible(ink->palette) && !flow_select_drag(f, dx, dy, FALSE) &&
               (!f->presenting || f->d->zoom > 1.))
        flow_move(f, f->start - dy, f->pan_start + dx);
}
static void flow_ink_end(GtkGestureDrag *gesture, double dx, double dy, Flow *f) {
    Ink *ink = f->d->ink;
    if (!ink->dragging) flow_select_drag(f, dx, dy, TRUE);
    if (ink->dragging && ink->flow_page)
        ink_end(gesture, dx, dy, ink);
}
