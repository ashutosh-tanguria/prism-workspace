// Slide presets split the existing editable body after its first line, without rewriting it.
// Fractions mirror the native PPTX writer's independent title and content frames.
static void slide_frame(cairo_t *c, J *p, const char *text, gboolean heading, gboolean centered,
                        double size, double x, double y, double w, double h) {
    if (!text || !*text)
        return;
    g_autoptr(PangoLayout) l = pango_cairo_create_layout(c);
    pango_layout_set_width(l, w * PANGO_SCALE);
    pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_alignment(l, centered ? PANGO_ALIGN_CENTER : PANGO_ALIGN_LEFT);
    if (g_str_has_prefix(text, "# "))
        text += 2;
    S(markup) = rich(text);
    pango_layout_set_markup(l, markup, -1);
    int height;
    for (;;) {
        font(l, integer(p, "font"), size, heading);
        pango_layout_get_pixel_size(l, NULL, &height);
        if (height <= h || size <= 9)
            break;
        size = MAX(9, size * .9);
    }
    if (height > h) {
        pango_layout_set_height(l, h * PANGO_SCALE);
        pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
    }
    color(c, inks[integer(p, "paper")]);
    cairo_move_to(c, x, y);
    pango_cairo_show_layout(c, l);
}
static void slide_preset(cairo_t *c, J *p, double w, double h) {
    g_auto(GStrv) blocks = g_strsplit(str(p, "body"), "\n", 2);
    if (!blocks[0])
        return;
    int mode = integer(p, "slideLayout");
    const double frames[][8] = {
        {.08,.30,.84,.22, .12,.55,.76,.33},
        {.07,.08,.86,.20, .07,.31,.86,.60},
        {.06,.16,.38,.68, .52,.16,.42,.68}
    };
    const double *f = frames[CLAMP(mode, 1, 3)-1];
    slide_frame(c, p, blocks[0], TRUE, mode == 1, MIN(w,h) * .083,
                w*f[0], h*f[1], w*f[2], h*f[3]);
    slide_frame(c, p, blocks[1], FALSE, mode == 1, 21,
                w*f[4], h*f[5], w*f[6], h*f[7]);
}
