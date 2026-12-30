// One-level, explicit indexing. No symlinks, no automatic directory traversal.
static char *search_path(void) {
    return g_build_filename(g_get_user_data_dir(), "prism", "search.sqlite", NULL);
}
static char *extract_office(const char *path) {
    struct archive *a = archive_read_new();
    archive_read_support_format_zip(a);
    struct archive_entry *e;
    GString *t = g_string_new(NULL);
    if (archive_read_open_filename(a, path, 65536) == ARCHIVE_OK) {
        int files = 0;
        while (archive_read_next_header(a, &e) == ARCHIVE_OK && ++files < 4000 && t->len < 524288) {
            const char *n = archive_entry_pathname(e);
            if (!n || !g_str_has_suffix(n, ".xml") ||
                !(EQ(n, "word/document.xml") || EQ(n, "xl/sharedStrings.xml") ||
                  g_str_has_prefix(n, "ppt/slides/slide") ||
                  g_str_has_prefix(n, "xl/worksheets/sheet") || EQ(n, "content.xml")))
                continue;
            gboolean tag = FALSE;
            char buf[8192];
            ssize_t read;
            while (t->len < 524288 && (read = archive_read_data(a, buf, sizeof buf)) > 0)
                for (int j = 0; j < read; j++) {
                    if (buf[j] == '<') {
                        tag = TRUE;
                        g_string_append_c(t, ' ');
                    } else if (buf[j] == '>')
                        tag = FALSE;
                    else if (!tag)
                        g_string_append_c(t, buf[j]);
                }
        }
    }
    archive_read_free(a);
    return g_string_free(t, FALSE);
}
static char *extract_text(const char *p) {
    FILE *f = fopen(p, "rb");
    if (!f)
        return NULL;
    char *txt = g_malloc0(524289);
    size_t n = fread(txt, 1, 524288, f);
    fclose(f);
    if (n > 5 && !memcmp(txt, "%PDF-", 5)) {
        g_free(txt);
        S(path) = scratch("txt");
        g_autoptr(GSubprocess) proc =
            g_subprocess_new(G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL, "timeout", "8", "pdftotext", "-f",
                             "1", "-l", "80", p, path, NULL);
        if (!proc || !g_subprocess_wait_check(proc, NULL, NULL)) {
            g_unlink(path);
            return NULL;
        }
        f = fopen(path, "rb");
        g_unlink(path);
        if (!f)
            return NULL;
        txt = g_malloc0(524289);
        n = fread(txt, 1, 524288, f);
        fclose(f);
    } else if (n >= 2 && !memcmp(txt, "PK", 2)) {
        g_free(txt);
        return extract_office(p);
    }
    if (memchr(txt, 0, n)) {
        g_free(txt);
        return NULL;
    }
    return txt;
}
static int build_index(const char *folder) {
    g_autoptr(GDir) dir = g_dir_open(folder, 0, NULL);
    if (!dir)
        return 1;
    S(path) = search_path();
    sqlite3 *ix = NULL;
    if (sqlite3_open(path, &ix) != SQLITE_OK)
        return 1;
    if (sqlite3_exec(ix,
                     "PRAGMA max_page_count=12288; CREATE VIRTUAL TABLE IF NOT EXISTS docs USING "
                     "fts5(path UNINDEXED,stamp UNINDEXED,body);BEGIN IMMEDIATE",
                     NULL, NULL, NULL))
        return 1;
    sqlite3_stmt *check, *insert, *del;
    sqlite3_prepare_v2(ix, "SELECT stamp FROM docs WHERE path=?", -1, &check, NULL);
    sqlite3_prepare_v2(ix, "INSERT INTO docs VALUES(?,?,?)", -1, &insert, NULL);
    sqlite3_prepare_v2(ix, "DELETE FROM docs WHERE path=?", -1, &del, NULL);
    // Retire disappeared and replaced files only within the explicitly refreshed folder.
    sqlite3_stmt *old = NULL;
    if (sqlite3_prepare_v2(ix, "SELECT path FROM docs", -1, &old, NULL) != SQLITE_OK)
        return 1;
    g_autoptr(GPtrArray) stale = g_ptr_array_new_with_free_func(g_free);
    while (sqlite3_step(old) == SQLITE_ROW) {
        const char *path = (const char *)sqlite3_column_text(old, 0);
        S(parent) = g_path_get_dirname(path);
        GStatBuf st;
        if (EQ(parent, folder) &&
            (g_lstat(path, &st) || !S_ISREG(st.st_mode) || st.st_size > 64 * 1024 * 1024))
            g_ptr_array_add(stale, g_strdup(path));
    }
    sqlite3_finalize(old);
    for (guint j = 0; j < stale->len; j++) {
        sqlite3_bind_text(del, 1, stale->pdata[j], -1, SQLITE_TRANSIENT);
        if (sqlite3_step(del) != SQLITE_DONE)
            return 1;
        sqlite3_reset(del);
    }
    const char *name;
    int count = 0;
    while ((name = g_dir_read_name(dir)) && count < 400) {
        if (*name == '.' || !g_utf8_validate(name, -1, NULL))
            continue;
        S(p) = g_build_filename(folder, name, NULL);
        GStatBuf st;
        if (g_lstat(p, &st) || !S_ISREG(st.st_mode) || st.st_size > 64 * 1024 * 1024)
            continue;
        S(ext) = g_ascii_strdown(name, -1);
        if (!g_regex_match_simple("\\.(txt|md|pdf|json|csv|xml|html|css|ts|js|yaml|toml|rs|h|c|cpp|"
                                  "java|kt|go|log|py|docx|pptx|xlsx|odt|odp|ods)$",
                                  ext, 0, 0))
            continue;
        count++;
        sqlite3_int64 stamp = st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec;
        sqlite3_bind_text(check, 1, p, -1, SQLITE_TRANSIENT);
        gboolean same = sqlite3_step(check) == SQLITE_ROW && sqlite3_column_int64(check, 0) == stamp;
        sqlite3_reset(check);
        if (same)
            continue;
        sqlite3_bind_text(del, 1, p, -1, SQLITE_TRANSIENT);
        sqlite3_step(del);
        sqlite3_reset(del);
        S(t) = extract_text(p);
        if (!t || !*t)
            continue;
        S(body) = g_utf8_make_valid(t, -1);
        sqlite3_bind_text(insert, 1, p, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(insert, 2, stamp);
        sqlite3_bind_text(insert, 3, body, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(insert) != SQLITE_DONE)
            return 1;
        sqlite3_reset(insert);
    }
    sqlite3_finalize(check);
    sqlite3_finalize(insert);
    sqlite3_finalize(del);
    int rc = sqlite3_exec(ix, "COMMIT", NULL, NULL, NULL);
    sqlite3_close(ix);
    return rc;
}

static int index_dir(const char *dir) {
    S(folder) = g_canonicalize_filename(dir, NULL);
    S(state) = g_build_filename(g_get_user_data_dir(), "prism", NULL);
    if (g_mkdir_with_parents(state, 0700))
        return 1;
    temp = g_dir_make_tmp("prism-search-XXXXXX", NULL);
    if (!temp)
        return 1;
    int rc = build_index(folder);
    g_rmdir(temp);
    return rc;
}
