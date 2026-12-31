// Continuous reader: variable page geometry, viewport-driven requests and bounded LRU.
#include "flow_math.h"
enum { FLOW_SLOTS = 24, FLOW_PENDING = 2 };
#define FLOW_BYTES (64u * 1024u * 1024u)
typedef struct {
    int number;
    cairo_surface_t *image;
    char *pending;
    J *lines;
    guint64 used;
    int resolution, requested_resolution;
    gboolean failed, decoding;
} Leaf;
typedef struct {
    Doc *d;
    W *area, *single, *rail, *frame, *dock, *counter;
    double restore;
    int restore_row;
    GtkAdjustment *scroll;
    GSubprocess *worker;
    gboolean busy, fallback, syncing;
    guint idle, tick;
    gint64 last_tick;
    double target_y, target_pan, pinch_x, pinch_y;
    gint64 input_time;
    Leaf leaves[FLOW_SLOTS];
    double *ratios, *offsets;
    int ratio_count, rows, columns, width, height;
    int requested_page;
    double y, pan, start, pan_start, aspect, layout_zoom, gesture_zoom;
    gboolean layout_fit, started, pinching, presenting, old_fullscreen, old_fit;
    int old_mode, old_columns;
    double old_zoom;
    gint64 page_time;
    guint load, save;
    guint64 clock;
} Flow;
static void drop_leaf(Leaf *l) {
    g_clear_pointer(&l->image, cairo_surface_destroy);
    g_clear_pointer(&l->pending, g_free);
    if (l->lines) json_object_put(l->lines);
    *l = (Leaf){0};
}
static void flow_free(gpointer p) {
    Flow *f = p;
    if (f->idle) g_source_remove(f->idle);
    if (f->load) g_source_remove(f->load);
    if (f->save) g_source_remove(f->save);
    for (int j = 0; j < FLOW_SLOTS; j++) drop_leaf(&f->leaves[j]);
    if (f->worker) g_subprocess_force_exit(f->worker);
    g_clear_object(&f->worker);
    g_free(f->ratios);
    g_free(f->offsets);
    g_free(f);
}
static void pdf_index(Doc *);
static gboolean flow_save(gpointer p) {
    Flow *f = p;
    f->save = 0;
    if (f->columns) pdf_index(f->d);
    if (pref("history", 1)) {
        S(k) = reading_key(f->d, "reading");
        num(k, f->d->number);
        if (f->columns == 1 && f->offsets && f->rows && f->width > 1) {
            int row = prism_row_at(f->offsets,f->rows,f->y);
            double fraction = (f->y - f->offsets[row]) / MAX(1.,f->offsets[row+1]-f->offsets[row]);
            S(key) = reading_key(f->d,"reading-offset");
            num(key, (int)round(100000 * prism_clamp(fraction,0,1)));
            S(page) = reading_key(f->d,"reading-offset-page");
            num(page, f->d->number);
            S(top) = reading_key(f->d,"reading-top");
            num(top,row+1);
        }
    }
    return G_SOURCE_REMOVE;
}
static double flow_ratio(Flow *f, int page) {
    double r = page > 0 && page <= f->ratio_count && f->ratios[page - 1] > 0 ?
        f->ratios[page - 1] : f->aspect;
    return isfinite(r) ? CLAMP(r, .01, 100.) : .707;
}
static double flow_height(Flow *f, int page) {
    return prism_page_height(flow_ratio(f, page), MAX(1., (f->width - 16.) / f->columns),
                             MAX(1, f->height - 16), f->d->zoom, f->d->fit_width);
}
static double flow_top(Flow *f, int page) {
    int row = (page-1) / f->columns;
    double inset = f->presenting ? MAX(6., (f->height - flow_height(f,page))/2.) : 6.;
    return f->offsets[row] - f->y + inset;
}
static void flow_layout(Flow *f, int width, int height) {
    if (!f->columns || width < 1 || height < 1) return;
    int rows = (f->d->count + f->columns - 1) / f->columns;
    if (f->offsets && f->rows == rows && f->width == width && f->height == height &&
        f->layout_zoom == f->d->zoom && f->layout_fit == f->d->fit_width) return;
    int old = f->offsets ? prism_row_at(f->offsets, f->rows, f->y) : 0;
    double fraction = f->offsets && f->rows ? (f->y - f->offsets[old]) /
        MAX(1., f->offsets[old + 1] - f->offsets[old]) : 0;
    f->width = width; f->height = height; f->rows = rows;
    f->layout_zoom = f->d->zoom; f->layout_fit = f->d->fit_width;
    f->offsets = g_renew(double, f->offsets, rows + 1);
    f->offsets[0] = 0;
    for (int r = 0; r < rows; r++) {
        double h = 1;
        for (int col = 0; col < f->columns; col++) {
            int p = r * f->columns + col + 1;
            if (p <= f->d->count) h = MAX(h, flow_height(f, p));
        }
        f->offsets[r + 1] = f->offsets[r] + (f->presenting ? MAX(height, h + 12) : h + 12);
    }
    if (rows) {
        if (f->requested_page > 0) {
            old = CLAMP((f->requested_page - 1) / f->columns, 0, rows - 1);
            fraction = 0;
            if (width > 1 && height > 1) {
                f->requested_page = 0;
                if (f->restore_row > 0) old = f->restore_row-1;
                f->restore_row = 0;
                fraction = f->restore;
                f->restore = 0;
            }
        }
        old = CLAMP(old, 0, rows - 1);
        f->y = prism_clamp(f->offsets[old] + fraction * (f->offsets[old + 1] - f->offsets[old]),
                           0, f->offsets[rows] - height);
    }
}
static void flow_schedule(Flow *f);
static void flow_move(Flow *f, double y, double pan) {
    flow_layout(f, gtk_widget_get_width(f->area), gtk_widget_get_height(f->area));
    if (!f->offsets || !f->rows) return;
    f->y = prism_clamp(y, 0, f->offsets[f->rows] - f->height);
    double maxpan = MAX(0., (f->width * f->d->zoom - f->width) / 2);
    f->pan = CLAMP(pan, -maxpan, maxpan);
    if (g_getenv("PRISM_PROFILE") && !f->input_time) f->input_time = g_get_monotonic_time();
    f->syncing = TRUE;
    gtk_adjustment_configure(f->scroll,f->y,0,MAX(f->height,f->offsets[f->rows]),48,f->height*.9,f->height);
    f->syncing = FALSE;
    int first = 1 + f->columns * prism_visible_row(f->offsets, f->rows, f->y, f->height);
    if (f->y >= f->offsets[f->rows] - f->height - 1 && f->y > 0)
        first = f->d->count;
    if (first != f->d->number) {
        Doc *d = f->d;
        d->number = first;
        S(label) = F("%d / %d", first, d->count);
        gtk_label_set_text(GTK_LABEL(d->page), label);
        if (current(d->s) == d) gtk_label_set_text(GTK_LABEL(d->s->folio), label);
        gtk_label_set_text(GTK_LABEL(f->counter), label);
    }
    if (f->save) g_source_remove(f->save);
    f->save = g_timeout_add(450, flow_save, f);
    flow_schedule(f);
    gtk_widget_queue_draw(f->area);
}
#include "flow_scroll.h"
static void flow_jump(Flow *f, int page) {
    flow_stop_scroll(f);
    if (!f->columns) return;
    page = CLAMP(page, 1, f->d->count);
    if (gtk_widget_get_width(f->area) <= 1 || gtk_widget_get_height(f->area) <= 1) f->requested_page = page;
    flow_layout(f, MAX(1, gtk_widget_get_width(f->area)), MAX(1, gtk_widget_get_height(f->area)));
    if (!f->rows) return;
    flow_move(f, f->offsets[(page - 1) / f->columns], f->pan);
    // Exact destination, even if the last short page cannot reach the top.
    f->d->number = page;
    S(t) = F("%d / %d", page, f->d->count);
    gtk_label_set_text(GTK_LABEL(f->counter), t);
    gtk_label_set_text(GTK_LABEL(f->d->page), t);
    if (current(f->d->s) == f->d) gtk_label_set_text(GTK_LABEL(f->d->s->folio), t);
    if (f->save) g_source_remove(f->save);
    f->save = g_timeout_add(350, flow_save, f);
}
static Leaf *flow_leaf(Flow *f, int page, gboolean create) {
    Leaf *victim = NULL;
    for (int j = 0; j < FLOW_SLOTS; j++) {
        Leaf *l = &f->leaves[j];
        if (l->number == page) { l->used = ++f->clock; return l; }
        if (!l->pending && (!victim || l->used < victim->used)) victim = l;
    }
    if (!create || !victim) return NULL;
    drop_leaf(victim); victim->number = page; victim->used = ++f->clock;
    return victim;
}
static void flow_trim(Flow *f, Leaf *keep) {
    gsize bytes = 0;
    for (int j = 0; j < FLOW_SLOTS; j++) {
        cairo_surface_t *p = f->leaves[j].image;
        if (p) bytes += (gsize)cairo_image_surface_get_stride(p) * cairo_image_surface_get_height(p);
    }
    while (bytes > FLOW_BYTES) {
        Leaf *victim = NULL;
        for (int j = 0; j < FLOW_SLOTS; j++) {
            Leaf *l = &f->leaves[j];
            if (l != keep && l->image && !l->pending && (!victim || l->used < victim->used)) victim = l;
        }
        if (!victim) break;
        bytes -= (gsize)cairo_image_surface_get_stride(victim->image) * cairo_image_surface_get_height(victim->image);
        drop_leaf(victim);
    }
}
// Decode immutable preview pixels off the GTK thread, then publish through a weak owner.
typedef struct { GWeakRef owner; char *path; GSubprocess *worker; int page, edge; gint64 start; } LeafDecode;
static void leaf_decode_free(gpointer p) {
    LeafDecode *r = p;
    g_clear_object(&r->worker); g_weak_ref_clear(&r->owner); g_free(r->path); g_free(r);
}
static void leaf_decode_thread(GTask *task, gpointer source, gpointer data, GCancellable *cancel) {
    LeafDecode *r = data;
    if (r->worker) {
        GInputStream *in = g_subprocess_get_stdout_pipe(r->worker);
        GOutputStream *out = g_subprocess_get_stdin_pipe(r->worker);
        S(cmd) = F("%d %d\n", r->page, r->edge);
        int dims[2];
        gsize n;
        cairo_surface_t *s = NULL;
        if (g_output_stream_write_all(out,cmd,strlen(cmd),NULL,NULL,NULL) &&
            g_input_stream_read_all(in,dims,sizeof dims,&n,NULL,NULL) && n == sizeof dims &&
            dims[0]>0 && dims[1]>0 && MAX(dims[0],dims[1]) == r->edge) {
            s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32,dims[0],dims[1]);
            gsize bytes = cairo_image_surface_get_stride(s)*dims[1];
            if (cairo_surface_status(s) || !g_input_stream_read_all(in,cairo_image_surface_get_data(s),bytes,&n,NULL,NULL) || n != bytes)
                g_clear_pointer(&s,cairo_surface_destroy);
            else cairo_surface_mark_dirty(s);
        }
        g_task_return_pointer(task,s,(GDestroyNotify)cairo_surface_destroy);
        return;
    }
    g_autoptr(GdkPixbuf) pix = gdk_pixbuf_new_from_file(r->path, NULL);
    g_unlink(r->path);
    cairo_surface_t *image = NULL;
    if (pix) {
        int w = gdk_pixbuf_get_width(pix), h = gdk_pixbuf_get_height(pix);
        if (w > 0 && h > 0 && w <= 4096 && h <= 4096) {
            image = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
            if (cairo_surface_status(image) != CAIRO_STATUS_SUCCESS) {
                cairo_surface_destroy(image); image = NULL;
            } else {
                const guchar *pixels = gdk_pixbuf_read_pixels(pix);
                int channels = gdk_pixbuf_get_n_channels(pix), stride = gdk_pixbuf_get_rowstride(pix);
                int dst_stride = cairo_image_surface_get_stride(image);
                guchar *dst = cairo_image_surface_get_data(image);
                for (int y = 0; y < h; y++) {
                    const guchar *row = pixels + y * stride;
                    guint32 *target = (guint32 *)(dst + y * dst_stride);
                    for (int x = 0; x < w; x++) {
                        const guchar *p = row + x * channels;
                        guint32 a = channels == 4 ? p[3] : 255;
                        target[x] = (a << 24) | (((p[0] * a + 127u) / 255u) << 16) |
                            (((p[1] * a + 127) / 255) << 8) | ((p[2] * a + 127) / 255);
                    }
                }
                cairo_surface_mark_dirty(image);
            }
        }
    }
    g_task_return_pointer(task, image, image ? (GDestroyNotify)cairo_surface_destroy : NULL);
}
static gboolean flow_retire(gpointer data) {
    Flow *f = data;
    f->idle = 0;
    if (f->worker) g_subprocess_force_exit(f->worker);
    g_clear_object(&f->worker);
    return G_SOURCE_REMOVE;
}
static void leaf_decoded(GObject *source, GAsyncResult *result, gpointer data) {
    GTask *task = G_TASK(result);
    LeafDecode *request = g_task_get_task_data(task);
    cairo_surface_t *image = g_task_propagate_pointer(task, NULL);
    g_autoptr(GObject) owner = g_weak_ref_get(&request->owner);
    Doc *d = owner ? g_object_get_data(owner, "doc") : NULL;
    if (!d || !d->flow || !gtk_widget_get_root(d->root)) { if (image) cairo_surface_destroy(image); return; }
    Flow *f = d->flow;
    if (request->worker && request->worker == f->worker) {
        f->busy = FALSE;
        f->idle = g_timeout_add_seconds(45,flow_retire,f);
        if (g_getenv("PRISM_PROFILE")) g_printerr("page=%d edge=%d ready_us=%ld\n",
            request->page, request->edge, (long)(g_get_monotonic_time()-request->start));
        if (!image) {
            f->fallback = TRUE;
            g_subprocess_force_exit(f->worker);
            g_clear_object(&f->worker);
        }
    }
    for (int j = 0; j < FLOW_SLOTS; j++) {
        Leaf *l = &f->leaves[j];
        if (!EQ(l->pending, request->path)) continue;
        l->decoding = FALSE;
        l->failed = !image && !request->worker;
        if (image) { g_clear_pointer(&l->image, cairo_surface_destroy); l->image = image; image = NULL;
            l->resolution = l->requested_resolution; }
        g_clear_pointer(&l->pending, g_free);
        GStatBuf st;
        if (l->image && !g_stat(d->path, &st)) {
            S(k) = F("ink:%s:%ld:%ld:%d", d->path, (long)st.st_size, (long)st.st_mtime, l->number);
            S(lines) = get(k, "[]");
            if (l->lines) json_object_put(l->lines);
            l->lines = json_tokener_parse(lines);
        }
        flow_trim(f, l);
        gtk_widget_queue_draw(f->area);
        break;
    }
    if (image) cairo_surface_destroy(image);
    flow_schedule(f);
}
static void leaf_ready(Doc *d, const char *path) {
    Flow *f = d->flow;
    gboolean wanted = FALSE;
    for (int j = 0; j < FLOW_SLOTS; j++) {
        Leaf *l=&f->leaves[j];
        if (l->pending && EQ(l->pending,path)) { wanted=TRUE; l->decoding=TRUE; }
    }
    if (!wanted) { g_unlink(path); return; }
    LeafDecode *r = g_new0(LeafDecode, 1);
    r->path = g_strdup(path); g_weak_ref_init(&r->owner, d->root);
    if (f->worker && !f->fallback) {
        r->worker = g_object_ref(f->worker);
        if (f->idle) { g_source_remove(f->idle); f->idle = 0; }
        f->busy = TRUE;
        r->start = g_get_monotonic_time();
        for (int j=0; j<FLOW_SLOTS; j++) {
            Leaf *l = &f->leaves[j];
            if (EQ(l->pending,path)) { r->page=l->number; r->edge=l->requested_resolution; break; }
        }
    }
    GTask *task = g_task_new(NULL, NULL, leaf_decoded, NULL);
    g_task_set_task_data(task, r, leaf_decode_free);
    g_task_run_in_thread(task, leaf_decode_thread);
    g_object_unref(task);
}
static gboolean flow_load(gpointer data) {
    Flow *f = data; f->load = 0;
    if (!f->columns || !f->offsets || !f->rows || !gtk_widget_get_mapped(f->area)) return G_SOURCE_REMOVE;
    if (f->busy) return G_SOURCE_REMOVE;
    int pending = 0;
    int first = prism_row_at(f->offsets, f->rows, f->y) * f->columns + 1;
    int last = MIN(f->d->count, (prism_row_at(f->offsets, f->rows, f->y + f->height) + 1) * f->columns);
    for (int j = 0; j < FLOW_SLOTS; j++) {
        Leaf *l = &f->leaves[j];
        if (!l->pending) continue;
        if (!l->decoding && !preview_job_active(l->pending)) {
            g_clear_pointer(&l->pending,g_free); l->failed=FALSE; continue;
        }
        if (l->number < first - 1 || l->number > last + f->columns) {
            cancel_preview(l->pending);
            drop_leaf(l);
        } else pending++;
    }
    // Bound each burst; never flood the shared queue while scrolling.
    int end = MIN(MIN(last + f->columns, f->d->count), first + FLOW_SLOTS - 1);
    int per_page_limit = MAX(256, (int)sqrt((double)FLOW_BYTES / MAX(1, end - first + 1) / 4.));
    // Fill visible gaps before refining existing imagery. While moving, use
    // small previews. The final frame schedules a device-scale refinement.
    for (int pass = 0; pass < 3; pass++)
    for (int page = first; page <= end && pending < FLOW_PENDING; page++) {
        if ((pass == 2) != (page > last)) continue;
        Leaf *l = flow_leaf(f, page, TRUE);
        if (!l || l->pending || l->failed) continue;
        if (pass < 2 && !!l->image != pass) continue;
        double h = flow_height(f, page);
        int device = gtk_widget_get_scale_factor(f->area);
        int target = MIN(per_page_limit, CLAMP((int)ceil(MAX(h, h * flow_ratio(f, page)) * device * 1.12 / 256.) * 256, 256, 4096));
        if (f->tick || f->pinching || page > last || (!l->image && last > first))
            target = MIN(target, 896);
        if (l->image && l->resolution >= target * .93) continue;
        l->requested_resolution = target;
        l->pending = scratch("png");
        if (!f->fallback) {
            if (!f->worker) f->worker = g_subprocess_new(G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE,
                NULL,exe,"--pdf-worker",f->d->pdf,NULL);
            if (f->worker) { leaf_ready(f->d,l->pending); return G_SOURCE_REMOVE; }
            f->fallback = TRUE;
        }
        S(n) = F("%d", page);
        S(size) = F("%d", target);
        job(f->d->s, f->d, "flow-render", l->pending, (char *[]){f->d->pdf, n, size, NULL}, leaf_ready);
        pending++;
    }
    return G_SOURCE_REMOVE;
}
static void flow_schedule(Flow *f) {
    if (f->columns && !f->load && gtk_widget_get_mapped(f->area))
        f->load = g_timeout_add(f->pinching ? 90 : 8, flow_load, f);
}
static void flow_pdf_selection(Doc *, cairo_t *, int, int, int);
static void flow_draw(GtkDrawingArea *a, cairo_t *c, int width, int height, gpointer data) {
    Flow *f = data; Doc *d = f->d;
    if (!f->columns) return;
    flow_layout(f, width, height);
    if (!f->offsets || !f->rows) return;
    int first = prism_row_at(f->offsets, f->rows, f->y);
    gboolean missing = FALSE;
    for (int r = first; r < f->rows && f->offsets[r] - f->y < height; r++) {
        double y = flow_top(f, r * f->columns + 1);
        double cell = MAX(1., (width - 16.) / f->columns) * d->zoom;
        for (int col = 0; col < f->columns; col++) {
            int page = r * f->columns + col + 1;
            if (page > d->count) break;
            double h = flow_height(f, page), w = h * flow_ratio(f, page);
            double x = (width - cell * f->columns) / 2 + col * cell + (cell - w) / 2 + f->pan;
            Leaf *l = flow_leaf(f, page, FALSE);
            cairo_save(c);
            cairo_rectangle(c, x, y, w, h);
            cairo_clip(c);
            cairo_set_source_rgb(c, .94, .94, .94); cairo_paint(c);
            if (l && l->image) {
                int iw = cairo_image_surface_get_width(l->image), ih = cairo_image_surface_get_height(l->image);
                double scale = MIN(w / iw, h / ih);
                cairo_translate(c, x + (w - iw * scale) / 2, y + (h - ih * scale) / 2);
                cairo_scale(c, scale, scale);
                cairo_set_source_surface(c, l->image, 0, 0); cairo_paint(c);
                if (d->invert) {
                    cairo_set_operator(c, CAIRO_OPERATOR_DIFFERENCE);
                    cairo_set_source_rgb(c, 1, 1, 1); cairo_paint(c);
                    cairo_set_operator(c, CAIRO_OPERATOR_OVER);
                }
                Ink *live = d->ink;
                Ink ink = {.d = d, .lines = live->flow_page == page ? live->lines : l->lines, .aspect = (double)iw / ih};
                ink_draw(NULL, c, iw, ih, &ink);
                flow_pdf_selection(d, c, page, iw, ih);
            } else {
                S(t) = F("Page %d%s", page, l && l->failed ? " • unavailable" : "");
                cairo_set_source_rgb(c, .35, .35, .35);
                cairo_move_to(c, x + 12, y + 24); cairo_show_text(c, t);
                missing |= page < first * f->columns + 1 + FLOW_SLOTS && (!l || (!l->pending && !l->failed));
            }
            cairo_restore(c);
        }
    }
    if (f->input_time) {
        g_printerr("draw_us=%ld\n",(long)(g_get_monotonic_time()-f->input_time));
        f->input_time = 0;
    }
    if (missing) flow_schedule(f);
}
static void flow_zoom_at(Flow *f, double zoom, double x, double y) {
    flow_stop_scroll(f);
    if (!f->offsets || !f->rows) return;
    int row = prism_row_at(f->offsets, f->rows, f->y + y);
    int page = row * f->columns + 1;
    double local = (y - flow_top(f,page)) / flow_height(f,page);
    double old = f->d->zoom;
    f->d->zoom = CLAMP(zoom, .35, 5.);
    flow_layout(f, f->width, f->height);
    double pan = (f->pan - (x - f->width / 2.)) * f->d->zoom / old + x - f->width / 2.;
    flow_move(f, f->y + flow_top(f,page) + local * flow_height(f,page) - y, pan);
}
static void flow_tap(GtkGestureClick *g, int n, double x, double y, Flow *f) {
    if (n == 2 && !gtk_widget_get_visible(((Ink *)f->d->ink)->palette)) flow_zoom_at(f, f->d->zoom > 1.05 ? 1. : 2., x, y);
}
static void flow_scroll_changed_proxy(GtkAdjustment *adj, W *a) {
    Flow *f = g_object_get_data(G_OBJECT(a),"flow");
    if (!f->syncing && f->columns) { flow_stop_scroll(f); flow_move(f, gtk_adjustment_get_value(adj), f->pan); }
}
static gboolean flow_wheel(GtkEventControllerScroll *ctrl, double x, double y, Flow *f) {
    if (((Ink *)f->d->ink)->dragging) return TRUE;
    if (f->presenting && f->d->zoom <= 1 &&
        !(gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(ctrl)) & GDK_CONTROL_MASK)) {
        gint64 now = g_get_monotonic_time();
        if (fabs(y) > .1 && now - f->page_time > 220000) {
            flow_jump(f, f->d->number + (y > 0 ? 1 : -1));
            f->page_time = now;
        }
        return TRUE;
    }
    double scale = gtk_event_controller_scroll_get_unit(ctrl) == GDK_SCROLL_UNIT_WHEEL ? 90 : 1;
    if (gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(ctrl)) & GDK_CONTROL_MASK) {
        double px = f->width / 2., py = f->height / 2.;
        GdkEvent *ev = gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(ctrl));
        double ex, ey;
        GtkNative *native = gtk_widget_get_native(f->area);
        if (ev && native && gdk_event_get_position(ev, &ex, &ey)) {
            graphene_point_t from = GRAPHENE_POINT_INIT(ex, ey), to;
            if (gtk_widget_compute_point(GTK_WIDGET(native), f->area, &from, &to)) { px = to.x; py = to.y; }
        }
        flow_zoom_at(f, f->d->zoom * exp(-y * scale / 420.), px, py);
    } else flow_scroll_by(f, y * scale, -x * scale, scale > 1);
    return TRUE;
}
#include "flow_ink.h"
static void flow_pinch_begin(GtkGesture *g, GdkEventSequence *seq, Flow *f) {
    flow_stop_scroll(f);
    ink_cancel(NULL, NULL, f->d->ink);
    f->pinching = TRUE;
    f->gesture_zoom = f->d->zoom;
    f->pinch_x = f->width / 2.;
    f->pinch_y = f->height / 2.;
    gtk_gesture_get_bounding_box_center(g, &f->pinch_x, &f->pinch_y);
}
static void flow_pinch(GtkGestureZoom *g, double scale, Flow *f) {
    double x = f->width / 2., y = f->height / 2.;
    gtk_gesture_get_bounding_box_center(GTK_GESTURE(g), &x, &y);
    flow_zoom_at(f, f->gesture_zoom * scale, f->pinch_x, f->pinch_y);
    flow_move(f, f->y + f->pinch_y - y, f->pan + x - f->pinch_x);
    f->pinch_x = x;
    f->pinch_y = y;
}
static void flow_pinch_end(GtkGesture *g, GdkEventSequence *seq, Flow *f) {
    f->pinching = FALSE;
    if (f->load) { g_source_remove(f->load); f->load=0; }
    flow_schedule(f);
}
static void flow_single(Doc *d) {
    Flow *f = d->flow;
    if (!f || !f->columns) return;
    if (f->save) { g_source_remove(f->save); f->save = 0; flow_save(f); }
    flow_stop_scroll(f);
    flow_palette(f, f->single);
    f->columns = 0;
    gtk_widget_hide(f->rail); gtk_widget_hide(f->frame); gtk_widget_show(f->single);
    for (int j = 0; j < FLOW_SLOTS; j++) {
        if (f->leaves[j].pending) cancel_preview(f->leaves[j].pending);
        drop_leaf(&f->leaves[j]);
    }
}
static void flow_switch(Doc *d, int columns) {
    Flow *f = d->flow;
    if (!f) return;
    if (!columns) { if (f->columns) { flow_single(d); render(d); } return; }
    if (!d->count || !d->original) { msg(d->s, "Wait for PDF page count and preview"); return; }
    int page = d->number;
    if (!f->columns) {
        f->aspect = CLAMP(gdk_paintable_get_intrinsic_aspect_ratio(GDK_PAINTABLE(d->original)), .01, 100.);
        flow_palette(f, f->frame);
        gtk_widget_hide(f->single); gtk_widget_show(f->rail); gtk_widget_show(f->frame);
    }
    ink_cancel(NULL, NULL, d->ink);
    f->columns = columns; f->pan = 0;
    gtk_widget_grab_focus(f->area);
    g_clear_pointer(&f->offsets, g_free);
    flow_jump(f, page);
}
// The first preview has already been decoded by the single-page viewer.
// Seed only on initial entry, while d->number still identifies that texture.
static void flow_seed(Flow *f) {
    GdkTexture *texture = f->d->original;
    int w = gdk_texture_get_width(texture), h = gdk_texture_get_height(texture);
    if (w < 1 || h < 1 || MAX(w,h) > 2048) return;
    Leaf *l = flow_leaf(f,f->d->number,TRUE);
    if (!l || l->image || l->pending) return;
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32,w,h);
    if (cairo_surface_status(s)) { cairo_surface_destroy(s); return; }
    gdk_texture_download(texture,cairo_image_surface_get_data(s),cairo_image_surface_get_stride(s));
    cairo_surface_mark_dirty(s);
    l->image = s;
    l->resolution = MAX(w,h);
    Ink *ink = f->d->ink;
    if (ink && ink->lines) l->lines = json_object_get(ink->lines);
    flow_trim(f,l);
}
static void flow_default(Doc *d) {
    Flow *f = d->flow;
    if (f && !f->started && d->count && d->original) {
        f->started = TRUE;
        if (pref("continuous-default", 1)) {
            if (pref("history",1)) {
                S(page) = reading_key(d,"reading-offset-page");
                S(key) = reading_key(d,"reading-offset");
                if (pref(page,0)==d->number) {
                    S(top) = reading_key(d,"reading-top");
                    f->restore_row = CLAMP(pref(top,d->number),1,d->count);
                    f->restore = prism_clamp(pref(key,0)/100000.,0.,1.);
                }
            }
            flow_seed(f);
            d->fit_width = TRUE;
            flow_switch(d, 1);
        }
    }
}
static void flow_resize(GtkDrawingArea *area, int width, int height, Flow *f) {
    if (!f->columns || width < 2 || height < 2) return;
    flow_stop_scroll(f);
    flow_layout(f,width,height);
    flow_move(f,f->y,f->pan);
}
static void flow_previous(W *w, Flow *f) { flow_jump(f,f->d->number-1); }
static void flow_next(W *w, Flow *f) { flow_jump(f,f->d->number+1); }
static void flow_zoom_button(W *button, Flow *f) {
    double factor = EQ(gtk_widget_get_tooltip_text(button),"Zoom in") ? 1.2 : 1./1.2;
    flow_zoom_at(f,f->d->zoom*factor,f->width/2.,f->height/2.);
}
static void flow_fit(W *w, Flow *f) { flow_zoom_at(f,1.,f->width/2.,f->height/2.); }
static void flow_pointer(GtkEventControllerMotion *ctrl, double x, double y, Flow *f) {
    gtk_revealer_set_reveal_child(GTK_REVEALER(f->dock), !f->presenting && y > f->height - 90);
}
static void flow_leave(GtkEventControllerMotion *ctrl, Flow *f) {
    gtk_revealer_set_reveal_child(GTK_REVEALER(f->dock),FALSE);
}
static void flow_attach(Doc *d, W *row, W *single) {
    Flow *f = d->flow = g_new0(Flow, 1);
    f->single = single; f->d = d; f->aspect = .707;
    W *a = f->area = cl(gtk_drawing_area_new(), "paper");
    gtk_widget_set_focusable(a, TRUE);
    ON(a, "unmap", flow_unmap, f);
    f->frame = gtk_overlay_new();
    gtk_overlay_set_child(GTK_OVERLAY(f->frame),a);
    APP(row, wide(grow(f->frame)));
    gtk_widget_hide(f->frame);
    f->dock = gtk_revealer_new();
    gtk_revealer_set_transition_duration(GTK_REVEALER(f->dock),pref("motion",1) ? 170 : 0);
    gtk_widget_set_halign(f->dock,GTK_ALIGN_CENTER);
    gtk_widget_set_valign(f->dock,GTK_ALIGN_END);
    gtk_widget_set_margin_bottom(f->dock,14);
    W *tools = cl(box(0,3),"reader-dock");
    btn(tools,"go-up-symbolic","Previous page",flow_previous,f);
    f->counter = label("");
    APP(tools,f->counter);
    btn(tools,"go-down-symbolic","Next page",flow_next,f);
    btn(tools,"zoom-out-symbolic","Zoom out",flow_zoom_button,f);
    btn(tools,"zoom-fit-best-symbolic","Reset zoom",flow_fit,f);
    btn(tools,"zoom-in-symbolic","Zoom in",flow_zoom_button,f);
    btn(tools,"document-edit-symbolic","Annotate current page",palette_toggle,d->ink);
    gtk_revealer_set_child(GTK_REVEALER(f->dock),tools);
    gtk_overlay_add_overlay(GTK_OVERLAY(f->frame),f->dock);
    GtkEventController *motion = gtk_event_controller_motion_new();
    ON(motion,"motion",flow_pointer,f);
    ON(motion,"leave",flow_leave,f);
    gtk_widget_add_controller(f->frame,motion);
    g_object_set_data_full(G_OBJECT(a), "flow", f, flow_free);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(a), flow_draw, f, NULL);
    ON(a,"resize",flow_resize,f);
    GtkEventController *ctrl = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES);
    ON(ctrl, "scroll", flow_wheel, f); gtk_widget_add_controller(a, ctrl);
    f->scroll = gtk_adjustment_new(0,0,1,48,1,1);
    f->rail = cl(gtk_scrollbar_new(GTK_ORIENTATION_VERTICAL,f->scroll),"reader-rail");
    APP(row,f->rail); gtk_widget_hide(f->rail);
    g_signal_connect_object(f->scroll,"value-changed",G_CALLBACK(flow_scroll_changed_proxy),a,0);
    GtkGesture *g = gtk_gesture_click_new();
    ON(g,"pressed",flow_tap,f);
    gtk_widget_add_controller(a,GTK_EVENT_CONTROLLER(g));
    g = gtk_gesture_drag_new();
    ON(g, "cancel", ink_cancel, d->ink);
    ON(g, "drag-end", flow_ink_end, f);
    ON(g, "drag-begin", flow_press, f); ON(g, "drag-update", flow_drag, f);
    gtk_widget_add_controller(a, GTK_EVENT_CONTROLLER(g));
    g = gtk_gesture_zoom_new();
    ON(g, "begin", flow_pinch_begin, f); ON(g, "scale-changed", flow_pinch, f);
    ON(g, "end", flow_pinch_end, f); ON(g, "cancel", flow_pinch_end, f);
    gtk_widget_add_controller(a, GTK_EVENT_CONTROLLER(g));
}

static void flow_flush(Doc *d) {
    Flow *f = d->flow;
    if (f && f->save) { g_source_remove(f->save); f->save = 0; flow_save(f); }
}
