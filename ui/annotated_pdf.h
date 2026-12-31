// Runs in the conversion child. Keep a single read snapshot across all pages.
static int annotated_pdf(const char *output, const char *source, const char *original) {
    GStatBuf st;
    if (g_stat(original, &st) || !S_ISREG(st.st_mode)) return 1;
    g_autoptr(GObject) doc = pdf_open_native(source);
    if (!doc || poppler_document_get_n_pages(doc) < 1) return 1;
    S(file) = g_build_filename(g_get_user_data_dir(), "prism", "workspace.sqlite", NULL);
    sqlite3 *store = NULL;
    sqlite3_stmt *query = NULL;
    cairo_surface_t *surface = NULL;
    int result = 1;
    if (sqlite3_open_v2(file, &store, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK ||
        sqlite3_exec(store, "BEGIN", NULL, NULL, NULL) ||
        sqlite3_prepare_v2(store, "SELECT v FROM state WHERE k=?", -1, &query, NULL)) goto done;
    surface = cairo_pdf_surface_create(output, 1, 1);
    for (int n = 1; n <= poppler_document_get_n_pages(doc); n++) {
        g_autoptr(GObject) page = poppler_document_get_page(doc, n - 1);
        if (!page) goto done;
        double w, h;
        poppler_page_get_size(page, &w, &h);
        if (!(w >= 1 && h >= 1 && w <= 100000 && h <= 100000)) goto done;
        S(key) = F("ink:%s:%ld:%ld:%d", original, (long)st.st_size, (long)st.st_mtime, n);
        if (sqlite3_bind_text(query, 1, key, -1, SQLITE_TRANSIENT)) goto done;
        int row = sqlite3_step(query);
        if (row != SQLITE_ROW && row != SQLITE_DONE) goto done;
        J *lines = row == SQLITE_ROW ? json_tokener_parse((const char *)sqlite3_column_text(query, 0)) : NULL;
        sqlite3_reset(query);
        if (row == SQLITE_ROW && !json_object_is_type(lines,json_type_array)) {
            if (lines) json_object_put(lines);
            goto done;
        }
        cairo_pdf_surface_set_size(surface, w, h);
        cairo_t *cr = cairo_create(surface);
        cairo_save(cr);
        poppler_page_render(page, cr);
        cairo_restore(cr);
        if (lines) {
            int width = (int)round(w), height = (int)round(h);
            cairo_scale(cr, w / width, h / height);
            Ink ink = {.lines = lines, .aspect = (double)width / height};
            ink_draw(NULL, cr, width, height, &ink);
            json_object_put(lines);
        }
        cairo_show_page(cr);
        cairo_status_t status = cairo_status(cr);
        cairo_destroy(cr);
        if (status != CAIRO_STATUS_SUCCESS) goto done;
    }
    cairo_surface_finish(surface);
    result = cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS;
done:
    if (surface) cairo_surface_destroy(surface);
    sqlite3_finalize(query);
    sqlite3_close(store);
    return result;
}
static void export_marked(W *w, Doc *d) {
    if (!*TXT(d->export)) { gtk_widget_grab_focus(d->export); return; }
    job(d->s,NULL,"annotated-pdf",TXT(d->export),(char *[]){d->pdf,d->path,NULL},NULL);
}
