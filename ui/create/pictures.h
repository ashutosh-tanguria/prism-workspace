// Images are embedded as little-endian premultiplied BGRA after bounded preview decoding.
// On import validate dimensions and byte count. No embedded paths or decoders.
static void free_bitmap(J *l, void *p) { cairo_surface_destroy(p); }
static cairo_surface_t *bitmap(J *l) {
    cairo_surface_t *cached = json_object_get_userdata(l);
    if (cached)
        return cached;
    if (!numeric(l, "pw", 1, 1024) || !numeric(l, "ph", 1, 1024) || !bounded_text(l, "pixels", 5600000))
        return NULL;
    int w = integer(l, "pw"), h = integer(l, "ph");
    gsize n = 0;
    g_autofree guchar *data = g_base64_decode(str(l, "pixels"), &n);
    if (n != (gsize)w * h * 4)
        return NULL;
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    if (cairo_surface_status(surface)) {
        cairo_surface_destroy(surface);
        return NULL;
    }
    memcpy(cairo_image_surface_get_data(surface), data, n);
    cairo_surface_mark_dirty(surface);
    json_object_set_userdata(l, surface, free_bitmap);
    return surface;
}
static void place_bitmap(cairo_t *c, J *l, double x, double y, double w, double h) {
    cairo_surface_t *image = bitmap(l);
    if (!image)
        return;
    cairo_translate(c, x + w / 2, y + h / 2);
    cairo_rotate(c, (integer(l, "rotation") % 4) * G_PI_2);
    if (integer(l, "rotation") % 2) {
        double tmp = w;
        w = h;
        h = tmp;
    }
    cairo_scale(c, (integer(l, "flip") ? -1. : 1.) * w / integer(l, "pw"), h / integer(l, "ph"));
    cairo_set_source_surface(c, image, -integer(l, "pw") / 2., -integer(l, "ph") / 2.);
    cairo_paint_with_alpha(c, integer(l, "fade") ? .5 : 1);
}
static J *image_object(GdkTexture *t, Ink *ink, int layout, gboolean full) {
    int sw = gdk_texture_get_width(t), sh = gdk_texture_get_height(t);
    if (sw <= 0 || sh <= 0 || sw > 4096 || sh > 4096)
        return NULL;
    cairo_surface_t *src = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, sw, sh);
    if (cairo_surface_status(src)) {
        cairo_surface_destroy(src);
        return NULL;
    }
    gdk_texture_download(t, cairo_image_surface_get_data(src), sw * 4);
    cairo_surface_mark_dirty(src);
    double ratio = MIN(1., (full ? 1024. : 640.) / MAX(sw, sh));
    int pw = MAX(1, round(sw * ratio)), ph = MAX(1, round(sh * ratio));
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pw, ph);
    if (cairo_surface_status(surface)) {
        cairo_surface_destroy(surface);
        cairo_surface_destroy(src);
        return NULL;
    }
    cairo_t *c = cairo_create(surface);
    cairo_scale(c, (double)pw / sw, (double)ph / sh);
    cairo_set_source_surface(c, src, 0, 0);
    cairo_paint(c);
    if (ink) {
        Ink copy = *ink;
        ink_draw(NULL, c, sw, sh, &copy);
    }
    cairo_destroy(c);
    cairo_surface_destroy(src);
    cairo_surface_flush(surface);
    S(bytes) = g_base64_encode(cairo_image_surface_get_data(surface), pw * ph * 4);
    cairo_surface_destroy(surface);
    J *l = json_object_new_object();
    double scale =
        MIN((double)sizes[layout][0] / pw, (double)sizes[layout][1] / ph) * (full ? 1. : .48);
    double w = pw * scale, h = ph * scale;
    setj(l, "x", jd((sizes[layout][0] - w) / 2));
    setj(l, "y", jd((sizes[layout][1] - h) / 2));
    setj(l, "w", jd(w));
    setj(l, "h", jd(h));
    setj(l, "pw", jd(pw));
    setj(l, "ph", jd(ph));
    setj(l, "type", jd(4));
    setj(l, "text", js(""));
    setj(l, "pixels", js(bytes));
    return l;
}
