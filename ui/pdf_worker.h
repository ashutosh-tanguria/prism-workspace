// Stable Poppler GLib ABI. Keep document parsing in the resource-limited child.
extern GObject *poppler_document_new_from_file(const char *, const char *, GError **);
extern GObject *poppler_document_get_page(GObject *, int);
extern void poppler_page_get_size(GObject *, double *, double *);
extern void poppler_page_render(GObject *, cairo_t *);

static int pdf_worker(const char *path) {
    g_autofree char *absolute = g_canonicalize_filename(path, NULL);
    g_autofree char *uri = g_filename_to_uri(absolute, NULL, NULL);
    g_autoptr(GObject) doc = uri ? poppler_document_new_from_file(uri, NULL, NULL) : NULL;
    if (!doc) return 1;
    int page, edge;
    while (scanf("%d %d", &page, &edge) == 2) {
        if (page < 1 || edge < 1 || edge > 4096) return 2;
        alarm(25);
        g_autoptr(GObject) p = poppler_document_get_page(doc, page - 1);
        if (!p) return 3;
        double w, h;
        poppler_page_get_size(p, &w, &h);
        if (!(w > 0 && h > 0 && isfinite(w) && isfinite(h))) return 4;
        double scale = edge / MAX(w,h);
        int dims[] = {CLAMP((int)round(w*scale),1,edge), CLAMP((int)round(h*scale),1,edge)};
        cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32,dims[0],dims[1]);
        cairo_t *cr = cairo_create(s);
        cairo_set_source_rgb(cr,1,1,1);
        cairo_paint(cr);
        cairo_scale(cr, scale, scale);
        poppler_page_render(p,cr);
        if (cairo_status(cr)) return 5;
        cairo_destroy(cr);
        cairo_surface_flush(s);
        size_t bytes = cairo_image_surface_get_stride(s)*dims[1];
        if (fwrite(dims,sizeof dims,1,stdout)!=1 ||
            fwrite(cairo_image_surface_get_data(s),bytes,1,stdout)!=1 || fflush(stdout)) return 6;
        cairo_surface_destroy(s);
        alarm(0);
    }
    return 0;
}
