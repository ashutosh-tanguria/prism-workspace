static void render(Doc *);
static char *reading_key(Doc *, const char *);
#include "flow.h"
static void zoom_apply(Doc *d) {
    if (!d->surface)
        return;
    GdkPaintable *p = gtk_picture_get_paintable(GTK_PICTURE(d->pic));
    if (!p)
        return;
    double aspect = gdk_paintable_get_intrinsic_aspect_ratio(p);
    if (aspect <= 0)
        return;
    int m = 2 * gtk_widget_get_margin_start(d->surface);
    double w = MAX(1, gtk_widget_get_width(d->scroll) - m),
           h = MAX(1, gtk_widget_get_height(d->scroll) - m);
    double fit = MIN(w, h * aspect);
    double width = (d->fit_width ? w : fit) * d->zoom;
    gtk_widget_set_size_request(d->pic, d->fit_width || d->zoom != 1 ? MIN(32000, round(width)) : -1,
                                d->fit_width || d->zoom != 1 ? MIN(32000, round(width / aspect)) : -1);
}
static void resized_reader(GtkAdjustment *a, GParamSpec *p, Doc *d) { zoom_apply(d); }
// Adjustment updates follow allocation; apply the anchor after GTK has laid out the new size.
typedef struct {
    Doc *d;
    double u, v, x, y;
    int frames;
} ZoomAnchor;
static gboolean single_anchor_tick(W *w, GdkFrameClock *clock, gpointer data) {
    ZoomAnchor *a = data;
    if (a->frames++ < 1) return G_SOURCE_CONTINUE;
    Doc *d = a->d;
    GtkAdjustment *h = gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(w));
    GtkAdjustment *v = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(w));
    gtk_adjustment_set_value(h, a->u * gtk_adjustment_get_upper(h) - a->x);
    gtk_adjustment_set_value(v, a->v * gtk_adjustment_get_upper(v) - a->y);
    d->zoom_tick = 0;
    return G_SOURCE_REMOVE;
}
static void single_zoom_at(Doc *d, double next, double x, double y) {
    if (!d->scroll || !d->original) return;
    GtkAdjustment *h = gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(d->scroll));
    GtkAdjustment *v = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(d->scroll));
    ZoomAnchor *a = g_new0(ZoomAnchor, 1);
    a->d = d;
    a->x = CLAMP(x, 0, gtk_adjustment_get_page_size(h));
    a->y = CLAMP(y, 0, gtk_adjustment_get_page_size(v));
    a->u = (gtk_adjustment_get_value(h) + a->x) / MAX(1., gtk_adjustment_get_upper(h));
    a->v = (gtk_adjustment_get_value(v) + a->y) / MAX(1., gtk_adjustment_get_upper(v));
    if (d->zoom_tick) gtk_widget_remove_tick_callback(d->scroll, d->zoom_tick);
    d->zoom = CLAMP(next, .35, 5.);
    zoom_apply(d);
    d->zoom_tick = gtk_widget_add_tick_callback(d->scroll, single_anchor_tick, a, g_free);
}
static gboolean single_wheel(GtkEventControllerScroll *ctrl, double dx, double dy, Doc *d) {
    if (!(gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(ctrl)) & GDK_CONTROL_MASK))
        return FALSE;
    double x = gtk_widget_get_width(d->scroll) / 2., y = gtk_widget_get_height(d->scroll) / 2.;
    GdkEvent *ev = gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(ctrl));
    GtkNative *native = gtk_widget_get_native(d->scroll);
    double ex, ey;
    if (ev && native && gdk_event_get_position(ev, &ex, &ey)) {
        graphene_point_t from = GRAPHENE_POINT_INIT(ex, ey), to;
        if (gtk_widget_compute_point(GTK_WIDGET(native), d->scroll, &from, &to)) { x = to.x; y = to.y; }
    }
    double scale = gtk_event_controller_scroll_get_unit(ctrl) == GDK_SCROLL_UNIT_WHEEL ? 90 : 1;
    single_zoom_at(d, d->zoom * exp(-dy * scale / 420.), x, y);
    return TRUE;
}
static void single_pinch_begin(GtkGesture *g, GdkEventSequence *seq, Doc *d) { d->pinch_base = d->zoom; }
static void single_pinch(GtkGestureZoom *g, double scale, Doc *d) {
    double x = gtk_widget_get_width(d->scroll) / 2., y = gtk_widget_get_height(d->scroll) / 2.;
    gtk_gesture_get_bounding_box_center(GTK_GESTURE(g), &x, &y);
    single_zoom_at(d, d->pinch_base * scale, x, y);
}
static void single_gestures(Doc *d) {
    GtkEventController *c = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_VERTICAL);
    gtk_event_controller_set_propagation_phase(c, GTK_PHASE_CAPTURE);
    ON(c, "scroll", single_wheel, d);
    gtk_widget_add_controller(d->scroll, c);
    GtkGesture *g = gtk_gesture_zoom_new();
    ON(g, "begin", single_pinch_begin, d);
    ON(g, "scale-changed", single_pinch, d);
    gtk_widget_add_controller(d->scroll, GTK_EVENT_CONTROLLER(g));
}

static void zoom_step(Doc *d, int k) {
    if (k == 0 || k == 2) d->fit_width = k == 2;
    double next = k && k != 2 ? CLAMP(d->zoom * (k > 0 ? 1.2 : 1 / 1.2), .35, 5.) : 1;
    Flow *f = d->flow;
    if (f && f->columns) flow_zoom_at(f, next, f->width / 2., f->height / 2.);
    else if (d->scroll) single_zoom_at(d, next, gtk_widget_get_width(d->scroll) / 2.,
                                        gtk_widget_get_height(d->scroll) / 2.);
}
static void reader_invert(Doc *d) {
    GdkTexture *src = d->original;
    if (!src)
        return;
    if (!d->invert) {
        gtk_picture_set_paintable(GTK_PICTURE(d->pic), GDK_PAINTABLE(src));
        return;
    }
    int w = gdk_texture_get_width(src), h = gdk_texture_get_height(src);
    if ((gsize)w * h > 16777216) {
        gtk_picture_set_paintable(GTK_PICTURE(d->pic), GDK_PAINTABLE(src));
        return;
    }
    guchar *pixels = g_malloc_n(w * h, 4);
    gdk_texture_download(src, pixels, w * 4);
    for (int j = 0; j < w * h * 4; j += 4)
        for (int c = 0; c < 3; c++)
            pixels[j + c] = pixels[j + 3] - pixels[j + c];
    g_autoptr(GBytes) bytes = g_bytes_new_take(pixels, w * h * 4);
    g_autoptr(GdkTexture) t = gdk_memory_texture_new(w, h, GDK_MEMORY_DEFAULT, bytes, w * 4);
    gtk_picture_set_paintable(GTK_PICTURE(d->pic), GDK_PAINTABLE(t));
}
static void reading_color(W *w, Shell *s) {
    const char *v = GTK_IS_ENTRY(w) ? TXT(w) : gtk_widget_get_tooltip_text(w);
    GdkRGBA color;
    if (!gdk_rgba_parse(&color, v)) {
        gtk_entry_set_placeholder_text(GTK_ENTRY(w), "Use #RRGGBB");
        return;
    }
    color.alpha = 1;
    S(value) = gdk_rgba_to_string(&color);
    put("reading-color", value);
    style();
}
static char *reading_key(Doc *d, const char *type) {
    GStatBuf st = {0};
    g_stat(d->path, &st);
    return F("%s:%ld:%ld:%s", type, (long)st.st_mtime, (long)st.st_size, d->path);
}
static void reader_action(W *w, Shell *s) {
    Doc *d = current(s);
    if (!d || !d->pic)
        return;
    const char *a = gtk_widget_get_tooltip_text(w);
    if (EQ(a, "Fit width"))
        zoom_step(d, 2);
    else if (EQ(a, "Invert / original")) {
        d->invert = !d->invert;
        Flow *f = d->flow;
        if (f && f->columns)
            gtk_widget_queue_draw(f->area);
        else
            reader_invert(d);
    } else if (d->pdf && (EQ(a, "Continuous") || EQ(a, "Two pages") || EQ(a, "Single page"))) {
        flow_switch(d, EQ(a, "Two pages") ? 2 : EQ(a, "Continuous") ? 1 : 0);
    } else if (d->pdf) {
        S(k) = reading_key(d, "bookmark");
        if (EQ(a, "Mark page")) {
            num(k, d->number);
            S(name) = F("Marked page %d", d->number);
            gtk_button_set_label(GTK_BUTTON(w), name);
            return;
        }
        int page = pref(k, 0);
        if (page > 0 && (!d->count || page <= d->count)) {
            Flow *f = d->flow;
            if (f && f->columns) flow_jump(f, page);
            else { d->number = page; render(d); }
        }
    }
    gtk_popover_popdown(GTK_POPOVER(gtk_widget_get_ancestor(w, GTK_TYPE_POPOVER)));
}
static void reader_options(W *b, Shell *s, gboolean pdf) {
    W *m = gtk_menu_button_new();
    APP(b, m);
    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(m), "view-more-symbolic");
    gtk_widget_set_tooltip_text(m, "Reading options");
    W *pop = gtk_popover_new(), *v = pad(box(1, 4), 6);
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(m), pop);
    gtk_popover_set_child(GTK_POPOVER(pop), v);
    btn(v, NULL, "Fit width", reader_action, s);
    btn(v, NULL, "Invert / original", reader_action, s);
    if (pdf) {
        W *layouts = box(0, 2);
        APP(v, layouts);
        btn(layouts, NULL, "Single page", reader_action, s);
        btn(layouts, NULL, "Continuous", reader_action, s);
        btn(layouts, NULL, "Two pages", reader_action, s);
        W *r = box(0, 4);
        APP(v, r);
        btn(r, NULL, "Mark page", reader_action, s);
        btn(r, NULL, "Go to mark", reader_action, s);
    }
    APP(v, label("Reading background"));
    const char *names[] = {"Neutral dark", "Warm charcoal", "Sepia", "Paper white", "True black"};
    const char *colors[] = {"#16181c", "#292321", "#e7d7b8", "#ffffff", "#000000"};
    for (int j = 0; j < 5; j++) {
        W *w = btn(v, NULL, names[j], reading_color, s);
        gtk_widget_set_tooltip_text(w, colors[j]);
    }
    W *custom = entry("Custom #RRGGBB • Enter");
    APP(v, custom);
    ON(custom, "activate", reading_color, s);
}
