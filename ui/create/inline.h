// The text editor keeps movable [[image:N]] tokens. Each becomes a single
// Pango shape so line breaking, pagination and PDF use the same geometry.
static void inline_render(cairo_t *c, PangoAttrShape *shape, gboolean path, gpointer unused) {
    if (path || !shape->data)
        return;
    double x, y;
    cairo_get_current_point(c, &x, &y);
    double w = shape->logical_rect.width / (double)PANGO_SCALE;
    double h = shape->logical_rect.height / (double)PANGO_SCALE;
    cairo_save(c);
    place_bitmap(c, shape->data, x, y - h, w, h);
    cairo_restore(c);
}
static J *inline_picture(J *page, int id) {
    J *layers = field(page, "layers");
    for (size_t j = 0; j < len(layers); j++) {
        J *l = at(layers, j);
        if (integer(l, "type") == 4 && integer(l, "inline") == id)
            return l;
    }
    return NULL;
}
static void inline_layout(PangoLayout *layout, J *page, const char *markup, double width, double height) {
    g_autoptr(GString) buffer = g_string_new(markup);
    J *layers = field(page, "layers");
    for (size_t j = 0; j < len(layers); j++) {
        J *l = at(layers, j);
        int id = integer(l, "inline");
        if (id < 1 || id > 64 || integer(l, "type") != 4)
            continue;
        S(marker) = F("[[image:%d]]", id);
        char glyph[8] = {0};
        g_unichar_to_utf8(0xf0000 + id, glyph);
        g_string_replace(buffer, marker, glyph, 0);
    }
    pango_layout_set_markup(layout, buffer->str, -1);
    const char *text = pango_layout_get_text(layout);
    PangoAttrList *attrs = pango_attr_list_copy(pango_layout_get_attributes(layout));
    if (!attrs)
        attrs = pango_attr_list_new();
    for (const char *p = text; *p; p = g_utf8_next_char(p)) {
        int id = (int)g_utf8_get_char(p) - 0xf0000;
        if (id < 1 || id > 64)
            continue;
        J *l = inline_picture(page, id);
        if (!l)
            continue;
        double scale = MIN(1., MIN(width / val(l, "w"), height / val(l, "h")));
        int w = round(val(l, "w") * scale * PANGO_SCALE);
        int h = round(val(l, "h") * scale * PANGO_SCALE);
        PangoRectangle rect = {0, -h, w, h};
        PangoAttribute *a = pango_attr_shape_new_with_data(&rect, &rect, l, NULL, NULL);
        a->start_index = p - text;
        a->end_index = g_utf8_next_char(p) - text;
        pango_attr_list_insert(attrs, a);
    }
    pango_layout_set_attributes(layout, attrs);
    pango_attr_list_unref(attrs);
}
