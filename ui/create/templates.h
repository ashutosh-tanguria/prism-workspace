// Reusable local templates use the same validated project data as Spaces.
// Values contain complete pixel strings, so no asset reference can be lost.
static gboolean template_save(const char *raw, J *root) {
    S(name) = g_strdup(raw ? raw : "");
    g_strstrip(name);
    gsize n = strlen(name);
    if (n < 1 || n > 80 || !g_utf8_validate(name, n, NULL))
        return FALSE;
    for (gsize i = 0; i < n; i++)
        if ((guchar)name[i] < 32 || name[i] == '/' || name[i] == '\\')
            return FALSE;
    if (!valid_project(root))
        return FALSE;
    S(json) = g_strdup(encode(root));
    if (strlen(json) > PROJECT_LIMIT)
        return FALSE;
    S(key) = F("Template:%s", name);
    return put(key, json);
}
static J *template_load(const char *name) {
    if (!name || !*name || strlen(name) > 80)
        return NULL;
    sqlite3_stmt *q = NULL;
    S(key) = F("Template:%s", name);
    if (sqlite3_prepare_v2(db, "SELECT v FROM state WHERE k=?1 AND length(v)<=?2", -1, &q, NULL))
        return NULL;
    sqlite3_bind_text(q, 1, key, -1, SQLITE_STATIC);
    sqlite3_bind_int(q, 2, PROJECT_LIMIT);
    J *root = NULL;
    if (sqlite3_step(q) == SQLITE_ROW) {
        const char *v = (const char *)sqlite3_column_text(q, 0);
        int bytes = sqlite3_column_bytes(q, 0);
        if (v)
            root = decode_project(v, bytes, expand_assets);
    }
    sqlite3_finalize(q);
    return root;
}
static GPtrArray *template_names(void) {
    GPtrArray *out = g_ptr_array_new_with_free_func(g_free);
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(db,
                           "SELECT k FROM state WHERE k LIKE 'Template:%' ORDER BY k LIMIT 100",
                           -1, &q, NULL) == SQLITE_OK) {
        while (sqlite3_step(q) == SQLITE_ROW)
            g_ptr_array_add(out, g_strdup((const char *)sqlite3_column_text(q, 0) + 9));
        sqlite3_finalize(q);
    }
    return out;
}
static void template_name_apply(W *w, Studio *s) {
    W *name = g_object_get_data(G_OBJECT(w), "name");
    if (!template_save(TXT(name), s->root)) {
        msg(s->d->s, "Use 1–80 characters without slashes");
        return;
    }
    S(label) = F("Template saved: %s", TXT(name));
    msg(s->d->s, label);
    dismiss(w);
}
static void save_template_dialog(W *w, Studio *s) {
    W *body = dialog(s->d->s, "Save as reusable template", 380, 170);
    APP(body, cl(label("Template name"), "muted"));
    W *name = entry("e.g. Weekly report");
    gtk_entry_set_max_length(GTK_ENTRY(name), 80);
    APP(body, name);
    W *apply = btn(body, NULL, "Save template", template_name_apply, s);
    g_object_set_data(G_OBJECT(apply), "name", name);
    gtk_widget_grab_focus(name);
}
