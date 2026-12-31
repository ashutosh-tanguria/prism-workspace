// Conversion child. Validate the exact selected page against the preview before writing.
// Only fresh raster surfaces reach the PDF writer. No source streams, text or links.
static int redact_pixels(const char *dest, const char *source, const char *preview, const char *spec) {
    g_autoptr(GObject) doc = pdf_open_native(source);
    if (!doc || strlen(spec) > 8192) return 1;
    int count = poppler_document_get_n_pages(doc);
    g_auto(GStrv) parts = g_strsplit(spec, ";", 0);
    int target = atoi(parts[0] ? parts[0] : "0");
    if (target < 1 || target > count || count > 2000 || !parts[1]) return 1;
    cairo_surface_t *saved = cairo_image_surface_create_from_png(preview);
    cairo_surface_t *fresh = pdf_raster(doc, target, 1600);
    gboolean same = fresh && !cairo_surface_status(saved) &&
        cairo_image_surface_get_width(saved) == cairo_image_surface_get_width(fresh) &&
        cairo_image_surface_get_height(saved) == cairo_image_surface_get_height(fresh) &&
        cairo_image_surface_get_stride(saved) == cairo_image_surface_get_stride(fresh);
    if (same) {
        cairo_surface_flush(saved);
        cairo_surface_flush(fresh);
        same = memcmp(cairo_image_surface_get_data(saved), cairo_image_surface_get_data(fresh),
            (size_t)cairo_image_surface_get_stride(fresh) * cairo_image_surface_get_height(fresh)) == 0;
    }
    cairo_surface_destroy(saved);
    if (fresh) cairo_surface_destroy(fresh);
    if (!same) return 1;
    cairo_surface_t *output = cairo_pdf_surface_create(dest, 1, 1);
    gboolean ok = TRUE;
    for (int n = 1; n <= count && ok; n++) {
        g_autoptr(GObject) page = poppler_document_get_page(doc, n - 1);
        if (!page) { ok = FALSE; break; }
        double w, h;
        poppler_page_get_size(page, &w, &h);
        if (!(w >= 1 && h >= 1 && w <= 14400 && h <= 14400)) { ok = FALSE; break; }
        cairo_surface_t *image = pdf_raster(doc, n, 3200);
        if (!image) { ok = FALSE; break; }
        int width = cairo_image_surface_get_width(image), height = cairo_image_surface_get_height(image);
        if (n == target) {
            cairo_surface_flush(image);
            unsigned char *pixels = cairo_image_surface_get_data(image);
            int stride = cairo_image_surface_get_stride(image);
            for (int i = 1; parts[i]; i++) {
                int l, t, r, b;
                char extra;
                if (sscanf(parts[i], "%6d,%6d,%6d,%6d%c", &l, &t, &r, &b, &extra) != 4 ||
                    l < 0 || t < 0 || r > 100000 || b > 100000 || r <= l || b <= t) {
                    ok = FALSE;
                    break;
                }
                int x0 = MAX(0, l * width / 100000 - 4);
                int y0 = MAX(0, t * height / 100000 - 4);
                int x1 = MIN(width, (r * width + 99999) / 100000 + 4);
                int y1 = MIN(height, (b * height + 99999) / 100000 + 4);
                for (int y = y0; y < y1; y++) {
                    guint32 *row = (guint32 *)(pixels + y * stride);
                    for (int x = x0; x < x1; x++) row[x] = 0xff000000;
                }
            }
            cairo_surface_mark_dirty(image);
        }
        cairo_pdf_surface_set_size(output, w, h);
        cairo_t *cr = cairo_create(output);
        cairo_scale(cr, w / width, h / height);
        cairo_set_source_surface(cr, image, 0, 0);
        cairo_paint(cr);
        cairo_show_page(cr);
        ok = ok && !cairo_status(cr);
        cairo_destroy(cr);
        cairo_surface_destroy(image);
    }
    cairo_surface_finish(output);
    ok = ok && !cairo_surface_status(output);
    cairo_surface_destroy(output);
    return !ok;
}
