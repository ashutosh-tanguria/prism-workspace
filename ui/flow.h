// Continuous and spread previews share a bounded window of decoded pages.
// Page offsets are in rows so resizes preserve the current reading position.
typedef struct {
    int number;
    GdkPixbuf *image;
    char *pending;
    J *lines;
} Leaf;
typedef struct {
    Doc *d;
    W *area, *single;
    Leaf leaves[6];
    double row, start, aspect, pan, pan_start;
    int columns;
    guint load;
} Flow;
static void drop_leaf(Leaf *l) {
    g_clear_object(&l->image);
    g_clear_pointer(&l->pending, g_free);
    if (l->lines)
        json_object_put(l->lines);
    *l = (Leaf){0};
}
static void flow_free(gpointer p) {
    Flow *f = p;
    if (f->load)
        g_source_remove(f->load);
    for (int j = 0; j < 6; j++)
        drop_leaf(&f->leaves[j]);
    g_free(f);
}
static void leaf_ready(Doc *d, const char *path) {
    Flow *f = d->flow;
    for (int j = 0; j < 6; j++) {
        Leaf *l = &f->leaves[j];
        if (!EQ(l->pending, path))
            continue;
        l->image = gdk_pixbuf_new_from_file(path, NULL);
        g_clear_pointer(&l->pending, g_free);
        GStatBuf st;
        if (!g_stat(d->path, &st)) {
            S(k) = F("ink:%s:%ld:%ld:%d", d->path, (long)st.st_size, (long)st.st_mtime, l->number);
            S(lines) = get(k, "[]");
            l->lines = json_tokener_parse(lines);
        }
        gtk_widget_queue_draw(f->area);
        break;
    }
    g_unlink(path);
}
static double row_height(Flow *f, int width, int height) {
    double fit = width / (f->columns * f->aspect);
    return MAX(1., f->d->fit_width ? fit : MIN(fit, height) * f->d->zoom) + 8;
}
static void flow_move(Flow *f, double row, double pan) {
    Doc *d = f->d;
    int width = gtk_widget_get_width(f->area), height = gtk_widget_get_height(f->area);
    double step = row_height(f, width, height);
    if (fabs(row - f->row) * f->columns >= 6) {
        cancel(d->s, d);
        d->serial = ++sequence;
        for (int j = 0; j < 6; j++)
            drop_leaf(&f->leaves[j]);
    }
    int rows = (d->count + f->columns - 1) / f->columns;
    double maxpan = MAX(0, ((step - 8) * f->aspect * f->columns - width) / 2);
    f->pan = CLAMP(pan, -maxpan, maxpan);
    f->row =
        CLAMP(row, 0, MAX(0., rows - MAX(1., height / step) + (step > height ? 1 - height / step : 0)));
    int first = 1 + f->columns * (int)floor(f->row);
    if (first != d->number) {
        d->number = first;
        S(label) = F("%d / %d", first, d->count);
        gtk_label_set_text(GTK_LABEL(d->page), label);
        if (current(d->s) == d)
            gtk_label_set_text(GTK_LABEL(d->s->folio), label);
        if (pref("history", 1)) {
            S(k) = reading_key(d, "reading");
            num(k, d->number);
        }
    }
    gtk_widget_queue_draw(f->area);
}
static gboolean flow_load(gpointer data) {
    Flow *f = data;
    f->load = 0;
    if (!f->columns)
        return G_SOURCE_REMOVE;
    Doc *d = f->d;
    int start = floor(f->row);
    for (int j = 0; j < 6; j++) {
        int page = start * f->columns + j + 1;
        if (page > d->count)
            break;
        Leaf *l = &f->leaves[page % 6];
        if (l->number != page || l->pending || l->image)
            continue;
        l->pending = scratch("png");
        S(n) = F("%d", page);
        job(d->s, d, "render", l->pending, (char *[]){d->pdf, n, NULL}, leaf_ready);
    }
    return G_SOURCE_REMOVE;
}
static void flow_draw(GtkDrawingArea *a, cairo_t *c, int width, int height, gpointer data) {
    Flow *f = data;
    Doc *d = f->d;
    if (!f->columns)
        return;
    double step = row_height(f, width, height), cell = (step - 8) * f->aspect;
    int start = floor(f->row);
    for (int j = 0; j < 6; j++) {
        int page = start * f->columns + 1 + j;
        if (page > d->count)
            break;
        double y = (start + j / f->columns - f->row) * step;
        if (y > height)
            break;
        double x = (width - cell * f->columns) / 2 + cell * (j % f->columns) + f->pan;
        Leaf *l = &f->leaves[page % 6];
        if (l->number != page) {
            drop_leaf(l);
            l->number = page;
            if (!f->load)
                f->load = g_timeout_add(45, flow_load, f);
        }
        if (!l->image)
            continue;
        int w = gdk_pixbuf_get_width(l->image), h = gdk_pixbuf_get_height(l->image);
        double scale = MIN((cell - 2) / w, (step - 8) / h);
        if (scale <= 0)
            continue;
        cairo_save(c);
        cairo_translate(c, x + (cell - w * scale) / 2, y + (step - 8 - h * scale) / 2);
        cairo_scale(c, scale, scale);
        cairo_rectangle(c, 0, 0, w, h);
        cairo_clip(c);
        gdk_cairo_set_source_pixbuf(c, l->image, 0, 0);
        cairo_paint(c);
        if (d->invert) {
            cairo_set_operator(c, CAIRO_OPERATOR_DIFFERENCE);
            cairo_set_source_rgb(c, 1, 1, 1);
            cairo_paint(c);
            cairo_set_operator(c, CAIRO_OPERATOR_OVER);
        }
        Ink ink = {.d = d, .lines = l->lines, .aspect = (double)w / h};
        ink_draw(NULL, c, w, h, &ink);
        cairo_restore(c);
    }
}
static gboolean flow_wheel(GtkEventControllerScroll *ctrl, double x, double y, Flow *f) {
    double scale = gtk_event_controller_scroll_get_unit(ctrl) == GDK_SCROLL_UNIT_WHEEL ? 80 : 1;
    flow_move(f,
              f->row + y * scale /
                           row_height(f, gtk_widget_get_width(f->area), gtk_widget_get_height(f->area)),
              f->pan - x * scale);
    return TRUE;
}
static void flow_press(GtkGestureDrag *g, double x, double y, Flow *f) {
    f->start = f->row;
    f->pan_start = f->pan;
}
static void flow_drag(GtkGestureDrag *g, double x, double y, Flow *f) {
    flow_move(
        f, f->start - y / row_height(f, gtk_widget_get_width(f->area), gtk_widget_get_height(f->area)),
        f->pan_start + x);
}
static void flow_single(Doc *d) {
    Flow *f = d->flow;
    if (!f || !f->columns)
        return;
    f->columns = 0;
    gtk_widget_hide(f->area);
    gtk_widget_show(f->single);
    for (int j = 0; j < 6; j++)
        drop_leaf(&f->leaves[j]);
}
static void flow_switch(Doc *d, int columns) {
    Flow *f = d->flow;
    if (!f)
        return;
    if (!columns) {
        if (f->columns) {
            flow_single(d);
            render(d);
        }
        return;
    }
    if (!d->count || !d->original) {
        msg(d->s, "Wait for PDF page count and preview");
        return;
    }
    if (!f->columns) {
        f->aspect = CLAMP(gdk_paintable_get_intrinsic_aspect_ratio(GDK_PAINTABLE(d->original)), .3, 3.);
        Ink *i = d->ink;
        if (gtk_widget_get_visible(i->palette))
            palette_toggle(NULL, i);
        gtk_widget_hide(f->single);
        gtk_widget_show(f->area);
    }
    f->columns = columns;
    flow_move(f, (d->number - 1) / columns, 0);
}
static void flow_attach(Doc *d, W *row, W *single) {
    Flow *f = d->flow = g_new0(Flow, 1);
    f->single = single;
    f->d = d;
    W *a = f->area = cl(gtk_drawing_area_new(), "paper");
    APP(row, wide(grow(a)));
    gtk_widget_hide(a);
    g_object_set_data_full(G_OBJECT(a), "flow", f, flow_free);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(a), flow_draw, f, NULL);
    GtkEventController *ctrl = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES);
    ON(ctrl, "scroll", flow_wheel, f);
    gtk_widget_add_controller(a, ctrl);
    GtkGesture *g = gtk_gesture_drag_new();
    ON(g, "drag-begin", flow_press, f);
    ON(g, "drag-update", flow_drag, f);
    gtk_widget_add_controller(a, GTK_EVENT_CONTROLLER(g));
}
