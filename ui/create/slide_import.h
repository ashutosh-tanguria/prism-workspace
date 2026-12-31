// Native DrawingML frame and table rendering. The editable body remains authoritative.
static const char *slide_color(J *o, const char *key, const char *fallback) {
    const char *hex = str(o, key);
    if (!hex || strlen(hex) != 7 || *hex != '#')
        return fallback;
    for (int i = 1; i < 7; i++)
        if (!g_ascii_isxdigit(hex[i])) return fallback;
    return hex;
}
static void slide_label(cairo_t *c, J *page, J *frame, const char *text,
                        double x, double y, double width, double height, gboolean header) {
    if (!text || !*text || width < 1 || height < 1)
        return;
    cairo_save(c);
    cairo_rectangle(c, x, y, width, height);
    cairo_clip(c);
    g_autoptr(PangoLayout) l = pango_cairo_create_layout(c);
    pango_layout_set_width(l, width * PANGO_SCALE);
    pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_alignment(l, CLAMP(integer(frame, "align"), 0, 2));
    pango_layout_set_text(l, text, -1);
    int type = integer(frame, "type");
    gboolean tabular = field(frame, "tableCols") != NULL || integer(frame, "barChart");
    double size = field(frame, "size") ? CLAMP(val(frame, "size"), 4., 180.)
                  : tabular ? 16
                  : type == 2 ? MIN(height * .62, 80)
                  : type == 3 ? MIN(height * .59, 70) : 16;
    gboolean heavy = header || (field(frame, "bold") ? integer(frame, "bold") : type == 2);
    int h;
    for (;;) {
        font_style(l, integer(page, "font"), size, heavy, integer(frame, "italic"));
        pango_layout_get_pixel_size(l, NULL, &h);
        if (h <= height || size <= 7) break;
        size = MAX(7, size * .9);
    }
    color(c, header ? "#FFFFFF" : slide_color(frame, "ink", inks[integer(page, "paper")]));
    cairo_move_to(c, x, y + (field(frame, "tableCols") ? MAX(0., (height - h) / 2.) : 0));
    pango_cairo_show_layout(c, l);
    cairo_restore(c);
}
static gboolean slide_import_body(cairo_t *c, J *p) {
    J *frames = field(p, "slideFrames");
    if (!json_object_is_type(frames, json_type_array) || !len(frames) || len(frames) > 64)
        return FALSE;
    g_auto(GStrv) lines = g_strsplit(str(p, "body"), "\n", -1);
    size_t count = g_strv_length(lines), next = 0;
    for (size_t i = 0; i < len(frames); i++) {
        J *f = at(frames, i);
        if (!ordinal(f, "first", count) || !ordinal(f, "last", count) ||
            integer(f, "first") < (int)next || integer(f, "first") >= integer(f, "last") ||
            !numeric(f, "x", -1200, 1200) || !numeric(f, "y", -1200, 1200) ||
            !numeric(f, "w", 1, 1600) || !numeric(f, "h", 1, 1600))
            return FALSE;
        while (next < (size_t)integer(f, "first"))
            if (*lines[next++]) return FALSE;
        next = integer(f, "last");
    }
    // A changed paragraph count must never hide newly typed content.
    while (next < count)
        if (*lines[next++]) return FALSE;
    for (size_t i = 0; i < len(frames); i++) {
        J *f = at(frames, i);
        int end = integer(f, "last");
        char *tail = lines[end];
        lines[end] = NULL;
        S(text) = g_strjoinv("\n", lines + integer(f, "first"));
        lines[end] = tail;
        slide_label(c, p, f, text, val(f, "x"), val(f, "y"), val(f, "w"), val(f, "h"), FALSE);
    }
    return TRUE;
}
static int slide_edges(J *weights, int limit, double extent, double *edges) {
    if (!json_object_is_type(weights, json_type_array) || !len(weights) || len(weights) > (size_t)limit)
        return 0;
    edges[0] = 0;
    for (size_t i = 0; i < len(weights); i++) {
        double v = json_object_get_double(at(weights, i));
        if (!(v >= 1 && v <= G_MAXUINT32)) return 0;
        edges[i + 1] = edges[i] + v;
    }
    double scale = extent / edges[len(weights)];
    for (size_t i = 1; i <= len(weights); i++) edges[i] *= scale;
    return len(weights);
}
static gboolean slide_table(cairo_t *c, J *p, J *l) {
    double xs[25], ys[65];
    int cols = slide_edges(field(l, "tableCols"), 24, val(l, "w"), xs);
    int rows = slide_edges(field(l, "tableRows"), 64, val(l, "h"), ys);
    if (!cols || !rows) return FALSE;
    g_auto(GStrv) cells = g_strsplit_set(str(l, "text"), "\t\n", -1);
    if (g_strv_length(cells) != (guint)(rows * cols)) return FALSE;
    cairo_translate(c, val(l, "x"), val(l, "y"));
    for (int r = 0; r < rows; r++) {
        gboolean header = !r && integer(l, "headerRow");
        for (int j = 0; j < cols; j++) {
            double w = xs[j + 1] - xs[j], h = ys[r + 1] - ys[r];
            cairo_rectangle(c, xs[j], ys[r], w, h);
            color(c, header ? "#295684" : (r % 2 ? "#EAF1F8" : "#FFFFFF"));
            cairo_fill_preserve(c);
            color(c, "#9BABBE");
            cairo_set_line_width(c, .65);
            cairo_stroke(c);
            slide_label(c, p, l, cells[r * cols + j], xs[j] + 4, ys[r] + 2, w - 8, h - 4, header);
        }
    }
    return TRUE;
}
