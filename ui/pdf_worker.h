// Stable Poppler GLib ABI. Keep document parsing in the resource-limited child.
extern GObject *poppler_document_new_from_file(const char *, const char *, GError **);
extern GObject *poppler_document_get_page(GObject *, int);
extern void poppler_page_get_size(GObject *, double *, double *);
extern void poppler_page_render(GObject *, cairo_t *);

extern int poppler_document_get_n_pages(GObject *);

static GObject *pdf_open_native(const char *path) {
    g_autofree char *absolute = g_canonicalize_filename(path, NULL);
    g_autofree char *uri = g_filename_to_uri(absolute, NULL, NULL);
    return uri ? poppler_document_new_from_file(uri, NULL, NULL) : NULL;
}

static cairo_surface_t *pdf_raster(GObject *doc, int page, int edge) {
    if (page < 1 || edge < 1 || edge > 4096) return NULL;
    g_autoptr(GObject) p = poppler_document_get_page(doc, page - 1);
    if (!p) return NULL;
    double w, h;
    poppler_page_get_size(p, &w, &h);
    if (!(w > 0 && h > 0 && isfinite(w) && isfinite(h))) return NULL;
    double scale = edge / MAX(w,h);
    int width = CLAMP((int)round(w*scale),1,edge);
    int height = CLAMP((int)round(h*scale),1,edge);
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32,width,height);
    cairo_t *cr = cairo_create(s);
    cairo_set_source_rgb(cr,1,1,1);
    cairo_paint(cr);
    cairo_scale(cr, scale, scale);
    poppler_page_render(p,cr);
    cairo_status_t status = cairo_status(cr);
    cairo_destroy(cr);
    if (status) g_clear_pointer(&s, cairo_surface_destroy);
    return s;
}

static int pdf_convert_native(int argc, char **v) {
    g_autoptr(GObject) doc = pdf_open_native(v[2]);
    if (!doc) return 1;
    if (argc == 5) {
        cairo_surface_t *s = pdf_raster(doc, atoi(v[3]), atoi(v[4]));
        if (!s) return 2;
        int status = cairo_surface_write_to_png(s,v[1]);
        cairo_surface_destroy(s);
        return status;
    }
    int count = poppler_document_get_n_pages(doc);
    if (count < 1 || count > 100000) return 3;
    FILE *out = fopen(v[1],"wb");
    if (!out) return 4;
    fprintf(out,"%d\n",count);
    for (int index=0; index<count; index++) {
        g_autoptr(GObject) page = poppler_document_get_page(doc,index);
        if (!page) { fclose(out); return 5; }
        double w,h;
        poppler_page_get_size(page,&w,&h);
        char width[G_ASCII_DTOSTR_BUF_SIZE], height[G_ASCII_DTOSTR_BUF_SIZE];
        fprintf(out,"%d %s %s\n",index+1,g_ascii_dtostr(width,sizeof width,w),
                g_ascii_dtostr(height,sizeof height,h));
    }
    int failed = ferror(out);
    return fclose(out) || failed;
}

static int pdf_worker(const char *path) {
    g_autoptr(GObject) doc = pdf_open_native(path);
    if (!doc) return 1;
    int page, edge;
    while (scanf("%d %d", &page, &edge) == 2) {
        if (page < 1 || edge < 1 || edge > 4096) return 2;
        alarm(25);
        cairo_surface_t *s = pdf_raster(doc,page,edge);
        if (!s) return 3;
        int dims[] = {cairo_image_surface_get_width(s),cairo_image_surface_get_height(s)};
        cairo_surface_flush(s);
        size_t bytes = cairo_image_surface_get_stride(s)*dims[1];
        if (fwrite(dims,sizeof dims,1,stdout)!=1 ||
            fwrite(cairo_image_surface_get_data(s),bytes,1,stdout)!=1 || fflush(stdout)) return 6;
        cairo_surface_destroy(s);
        alarm(0);
    }
    return 0;
}
