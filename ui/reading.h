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
    double width = d->fit_width ? w : fit * d->zoom;
    gtk_widget_set_size_request(d->pic, d->fit_width || d->zoom > 1 ? MIN(32000, round(width)) : -1,
                                d->fit_width || d->zoom > 1 ? MIN(32000, round(width / aspect)) : -1);
}
static void resized_reader(GtkAdjustment *a, GParamSpec *p, Doc *d) { zoom_apply(d); }
static void zoom_step(Doc *d, int k) {
    d->fit_width = k == 2;
    d->zoom = k && k != 2 ? CLAMP(d->zoom + k * .25, 1, 5) : 1;
    Flow *f = d->flow;
    if (f && f->columns)
        flow_move(f, f->row, 0);
    else
        zoom_apply(d);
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
            d->number = page;
            render(d);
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
