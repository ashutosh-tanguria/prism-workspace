typedef struct {
    Doc *doc;
    W *area, *dest, *notice;
    char *preview;
    int page;
    cairo_surface_t *image;
    GArray *regions;
    double x, y, dx, dy;
} Redaction;

static void redaction_free(gpointer data) {
    Redaction *r = data;
    cairo_surface_destroy(r->image);
    g_array_unref(r->regions);
    g_free(r->preview);
    g_free(r);
}

static void redaction_draw(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data) {
    Redaction *r = data;
    cairo_save(cr);
    cairo_scale(cr, width / (double)cairo_image_surface_get_width(r->image),
                    height / (double)cairo_image_surface_get_height(r->image));
    cairo_set_source_surface(cr, r->image, 0, 0);
    cairo_paint(cr);
    cairo_restore(cr);
    cairo_scale(cr, width, height);
    cairo_set_source_rgb(cr, 0, 0, 0);
    for (guint i = 0; i < r->regions->len; i++) {
        cairo_rectangle_t rect = g_array_index(r->regions, cairo_rectangle_t, i);
        cairo_rectangle(cr, rect.x, rect.y, rect.width, rect.height);
        cairo_fill(cr);
    }
    cairo_set_source_rgba(cr, 0.8, 0.1, 0.1, 0.55);
    cairo_rectangle(cr, r->x, r->y, r->dx, r->dy);
    cairo_fill(cr);
}

static void redaction_begin(GtkGestureDrag *drag, double x, double y, Redaction *r) {
    r->x = x / MAX(1, gtk_widget_get_width(r->area));
    r->y = y / MAX(1, gtk_widget_get_height(r->area));
}
static void redaction_update(GtkGestureDrag *drag, double dx, double dy, Redaction *r) {
    r->dx = CLAMP(dx / MAX(1, gtk_widget_get_width(r->area)), -r->x, 1-r->x);
    r->dy = CLAMP(dy / MAX(1, gtk_widget_get_height(r->area)), -r->y, 1-r->y);
    gtk_widget_queue_draw(r->area);
}
static void redaction_end(GtkGestureDrag *drag, double dx, double dy, Redaction *r) {
    redaction_update(drag, dx, dy, r);
    cairo_rectangle_t box = {MIN(r->x, r->x+r->dx), MIN(r->y, r->y+r->dy), fabs(r->dx), fabs(r->dy)};
    if (box.width > .001 && box.height > .001 && r->regions->len < 256)
        g_array_append_val(r->regions, box);
    else gtk_label_set_text(GTK_LABEL(r->notice), "Select a larger area. Maximum 256 regions per export.");
    r->dx = r->dy = 0;
}
static void redaction_undo(W *w, Redaction *r) {
    if (r->regions->len) g_array_set_size(r->regions, r->regions->len-1);
    gtk_widget_queue_draw(r->area);
}
static void redaction_export(W *w, Redaction *r) {
    if (!r->regions->len || !*TXT(r->dest)) {
        gtk_label_set_text(GTK_LABEL(r->notice), "Drag over sensitive content and enter a new output path.");
        return;
    }
    GString *spec = g_string_new(NULL);
    g_string_append_printf(spec, "%d", r->page);
    for (guint i = 0; i < r->regions->len; i++) {
        cairo_rectangle_t b = g_array_index(r->regions, cairo_rectangle_t, i);
        g_string_append_printf(spec, ";%d,%d,%d,%d", (int)floor(b.x*100000), (int)floor(b.y*100000),
            MIN(100000, (int)ceil((b.x+b.width)*100000)), MIN(100000, (int)ceil((b.y+b.height)*100000)));
    }
    job(r->doc->s, NULL, "redact-pixels", TXT(r->dest),
        (char *[]){r->doc->pdf, r->preview, spec->str, NULL}, NULL);
    g_string_free(spec, TRUE);
    gtk_window_destroy(GTK_WINDOW(gtk_widget_get_root(w)));
}

static void redaction_ready(Doc *d, const char *path) {
    const char *suffix = strrchr(path, '.');
    if (!suffix || atoi(suffix+1) < 1) return;
    cairo_surface_t *image = cairo_image_surface_create_from_png(path);
    if (cairo_surface_status(image)) { cairo_surface_destroy(image); return; }
    Redaction *r = g_new0(Redaction, 1);
    r->page = atoi(suffix+1);
    r->doc = d;
    r->image = image;
    r->preview = g_strdup(path);
    r->regions = g_array_new(FALSE, FALSE, sizeof(cairo_rectangle_t));
    S(title) = F("Remove pixels on page %d", r->page);
    W *panel = dialog(d->s, title, 850, 760);
    g_object_set_data_full(G_OBJECT(panel), "redaction", r, redaction_free);
    APP(panel, r->notice = label("Drag to remove pixels. All pages become images. Text, forms, links and signatures are lost."));
    APP(panel, label("Review the new PDF before sharing. Security qualification is pending."));
    r->area = gtk_drawing_area_new();
    gtk_widget_set_size_request(r->area, cairo_image_surface_get_width(image)*3/5,
                                cairo_image_surface_get_height(image)*3/5);
    gtk_widget_set_halign(r->area, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(r->area, GTK_ALIGN_START);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(r->area), redaction_draw, r, NULL);
    GtkGesture *drag = gtk_gesture_drag_new();
    ON(drag, "drag-begin", redaction_begin, r);
    ON(drag, "drag-update", redaction_update, r);
    ON(drag, "drag-end", redaction_end, r);
    gtk_widget_add_controller(r->area, GTK_EVENT_CONTROLLER(drag));
    APP(panel, scroll(r->area));
    W *row = box(0, 6);
    APP(panel, row);
    APP(row, wide(r->dest = entry("New output PDF path")));
    btn(row, NULL, "Undo region", redaction_undo, r);
    btn(row, NULL, "Export raster copy", redaction_export, r);
}
static void redaction_start(W *w, Doc *d) {
    S(page) = F("%d", MAX(1, d->number));
    S(preview) = scratch(page);
    job(d->s, d, "redact-preview", preview, (char *[]){d->pdf, page, NULL}, redaction_ready);
    gtk_window_destroy(GTK_WINDOW(gtk_widget_get_root(w)));
}
