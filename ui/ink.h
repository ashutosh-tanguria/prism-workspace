// Strokes use normalized source coordinates so fit and zoom need no resampling.
enum { PICK, PEN, PENCIL, MARK, ERASE, UNDER, STRIKE, COMMENT, STICKY, ARROW, RECT, OVAL, LASSO };
static const char *ink_tools[] = {"Select and move", "Pen",       "Pencil",         "Highlight",
                                  "Erase stroke",    "Underline", "Strike through", "Comment",
                                  "Sticky note",     "Arrow",     "Rectangle",      "Ellipse",
                                  "Lasso delete",    NULL};
typedef struct {
    W *palette, *tool, *color, *width, *opacity, *fill, *plane, *note, *radius;
    GQueue undo, redo;
    double left, top;
    int moving, flow_page;
    gboolean dragging;
    Doc *d;
    W *layer;
    J *lines, *active;
    double x, y, w, h, sx, sy, aspect;
    char *key, *before;
} Ink;
static void ink_release(void *p) {
    Ink *i = p;
    if (i->lines)
        json_object_put(i->lines);
    g_free(i->before);
    g_free(i->key);
    g_queue_clear_full(&i->undo, g_free);
    g_queue_clear_full(&i->redo, g_free);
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
    i->flow_page = 0;
    g_clear_pointer(&i->before, g_free);
    i->active = NULL;
    i->dragging = FALSE;
    gtk_widget_queue_draw(i->layer);
}
static int attr(J *l, const char *k, int fallback) {
    J *m = at(l, 0), *v = NULL;
    return json_object_object_get_ex(m, k, &v) ? json_object_get_int(v) : fallback;
}
static double coord(J *l, int k) { return json_object_get_double(at(l, k)); }
static void pdf_selection(Ink *, cairo_t *);
static void ink_draw(GtkDrawingArea *area, cairo_t *c, int w, int h, void *data) {
    Ink *i = data;
    GdkPaintable *p = i->aspect ? NULL : gtk_picture_get_paintable(GTK_PICTURE(i->d->pic));
    if ((!p && !i->aspect) || !i->lines)
        return;
    double ratio = i->aspect ? i->aspect : gdk_paintable_get_intrinsic_aspect_ratio(p);
    if (ratio <= 0)
        return;
    i->w = MIN(w, h * ratio);
    i->h = i->w / ratio;
    i->x = (w - i->w) / 2;
    i->y = (h - i->h) / 2;
    cairo_rectangle(c, i->x, i->y, i->w, i->h);
    cairo_clip(c);
    if (area)
        pdf_selection(i, c);
    cairo_set_line_join(c, CAIRO_LINE_JOIN_ROUND);
    cairo_set_line_cap(c, CAIRO_LINE_CAP_ROUND);
    for (int plane = 0; plane < 2; plane++)
        for (size_t k = 0; k < len(i->lines); k++) {
            J *l = at(i->lines, k);
            if (len(l) < 3 || attr(l, "plane", 0) != plane)
                continue;
            int tool = attr(l, "tool", json_object_get_int(at(l, 0)) ? MARK : PEN);
            double x = i->x + i->w * coord(l, 1), y = i->y + i->h * coord(l, 2),
                   u = i->x + i->w * coord(l, len(l) - 2), v = i->y + i->h * coord(l, len(l) - 1);
            double width = MAX(1, i->w * attr(l, "width", 4) / 1000.);
            double alpha = attr(l, "opacity", 100) / 100.;
            GdkRGBA color;
            gdk_rgba_parse(&color, ((const char *[]){
                                       "#ed3346", "#ffd037", "#48b8fb", "#27c78e", "#8766ee", "#161922",
                                       "#ffffff"})[CLAMP(attr(l, "color", tool == MARK), 0, 6)]);
            color.alpha = alpha * (tool == MARK ? .43 : tool == PENCIL ? .62 : 1.);
            cairo_save(c);
            gdk_cairo_set_source_rgba(c, &color);
            cairo_set_line_width(c, tool == MARK ? width * 6 : tool == PENCIL ? width * .55 : width);
            cairo_move_to(c, x, y);
            if (tool == COMMENT || tool == STICKY) {
                const char *t = json_object_get_string(json_object_object_get(at(l, 0), "note"));
                PangoLayout *layout = pango_cairo_create_layout(c);
                pango_layout_set_text(layout, t ? t : "", -1);
                pango_layout_set_width(layout, MAX(60, i->w * .23) * PANGO_SCALE);
                pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
                PangoFontDescription *f = pango_font_description_new();
                pango_font_description_set_absolute_size(f, MAX(10, i->w * .018) * PANGO_SCALE);
                pango_layout_set_font_description(layout, f);
                pango_font_description_free(f);
                int tw, th;
                pango_layout_get_pixel_size(layout, &tw, &th);
                if (tool == STICKY) {
                    cairo_rectangle(c, x, y, tw + 14, th + 14);
                    cairo_set_source_rgba(c, 1, .9, .51, alpha);
                    cairo_fill(c);
                    cairo_set_source_rgba(c, .1, .09, .1, alpha);
                    cairo_move_to(c, x + 7, y + 7);
                }
                pango_cairo_show_layout(c, layout);
                g_object_unref(layout);
                cairo_new_path(c);
            } else if (tool == RECT || tool == OVAL) {
                cairo_new_path(c);
                if (tool == RECT)
                    cairo_rectangle(c, x, y, u - x, v - y);
                else {
                    cairo_save(c);
                    cairo_translate(c, (x + u) / 2, (y + v) / 2);
                    cairo_scale(c, MAX(.1, fabs(u - x) / 2), MAX(.1, fabs(v - y) / 2));
                    cairo_arc(c, 0, 0, 1, 0, 2 * G_PI);
                    cairo_restore(c);
                }
                if (attr(l, "fill", 0)) {
                    color.alpha *= .3;
                    gdk_cairo_set_source_rgba(c, &color);
                    cairo_fill_preserve(c);
                    color.alpha = alpha;
                    gdk_cairo_set_source_rgba(c, &color);
                }
            } else if (tool == ARROW) {
                double angle = atan2(v - y, u - x), size = MAX(9, 4 * width);
                cairo_line_to(c, u, v);
                for (int j = -1; j <= 1; j += 2) {
                    cairo_move_to(c, u, v);
                    cairo_line_to(c, u - size * cos(angle + j * .52), v - size * sin(angle + j * .52));
                }
            } else if (tool == UNDER || tool == STRIKE) {
                double line = tool == UNDER ? MAX(y, v) : (y + v) / 2;
                cairo_move_to(c, x, line);
                cairo_line_to(c, u, line);
            } else {
                if (tool == LASSO)
                    cairo_set_dash(c, (double[]){5, 4}, 2, 0);
                for (size_t j = 1; j + 1 < len(l); j += 2)
                    cairo_line_to(c, i->x + i->w * coord(l, j), i->y + i->h * coord(l, j + 1));
            }
            cairo_stroke(c);
            cairo_restore(c);
        }
}
static void flow_ink_sync(Ink *);
#include "palette.h"
