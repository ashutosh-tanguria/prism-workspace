// Index a chosen folder. Recursive traversal is opt-in.
// Identity includes size and ctime to detect edits made with preserved mtimes.
// Keep the nanosecond prefix readable by older clients.
static char *index_version(const GStatBuf *st) {
    return F("%" G_GINT64_FORMAT ":v4:%lu:%lu:%" G_GINT64_FORMAT ":%" G_GINT64_FORMAT ":%ld",
             (gint64)st->st_mtim.tv_sec * 1000000000LL + st->st_mtim.tv_nsec,
             (unsigned long)st->st_dev,(unsigned long)st->st_ino,
             (gint64)st->st_size,(gint64)st->st_ctim.tv_sec,st->st_ctim.tv_nsec);
}
static void index_field(GString *text, J *object, const char *key) {
    J *value = field(object,key);
    if (text->len >= 4194304 || !json_object_is_type(value,json_type_string)) return;
    g_string_append_c(text,' ');
    g_string_append_len(text,json_object_get_string(value),MIN((gsize)json_object_get_string_len(value),4194304-text->len));
}
static char *index_project(int fd, gsize size) {
    if (!size || size > 32u<<20) return NULL;
    S(raw) = g_malloc(size+1);
    if (pread(fd,raw,size,0)!=(ssize_t)size) return NULL;
    raw[size]=0;
    J *root = json_tokener_parse(raw);
    J *pages = field(root,"pages");
    if (!json_object_is_type(pages,json_type_array) || len(pages)>100) {
        if (root) json_object_put(root);
        return NULL;
    }
    GString *text = g_string_new(NULL);
    for (size_t i=0;i<len(pages) && text->len<4194304;i++) {
        J *page = at(pages,i);
        const char *keys[] = {"body","notes","header","footer","sourceUrl",NULL};
        for (int j=0;keys[j];j++) index_field(text,page,keys[j]);
        J *layers = field(page,"layers"), *cells = field(page,"cells");
        if (json_object_is_type(layers,json_type_array))
            for (size_t j=0;j<len(layers) && j<64;j++) index_field(text,at(layers,j),"text");
        if (json_object_is_type(cells,json_type_object)) {
            json_object_object_foreach(cells,k,v) {
                (void)v;
                index_field(text,cells,k);
                if (text->len>=4194304) break;
            }
        }
    }
    json_object_put(root);
    return g_string_free(text,FALSE);
}

static char *search_path(void) {
    return g_build_filename(g_get_user_data_dir(), "prism", "search.sqlite", NULL);
}
static char *extract_office(int fd) {
    struct archive *a = archive_read_new();
    archive_read_support_format_zip(a);
    struct archive_entry *e;
    GString *t = g_string_new(NULL);
    if (archive_read_open_fd(a, fd, 65536) == ARCHIVE_OK) {
        int files = 0;
        size_t remaining = 16 << 20;
        while (archive_read_next_header(a, &e) == ARCHIVE_OK && ++files < 4000 && t->len < 524288) {
            const char *n = archive_entry_pathname(e);
            if (!n || !g_str_has_suffix(n, ".xml") ||
                !(EQ(n, "word/document.xml") || EQ(n, "xl/sharedStrings.xml") ||
                  g_str_has_prefix(n,"word/header") || g_str_has_prefix(n,"word/footer") ||
                  EQ(n,"word/comments.xml") || EQ(n,"word/footnotes.xml") || EQ(n,"word/endnotes.xml") ||
                  g_str_has_prefix(n,"ppt/notesSlides/notesSlide") ||
                  g_str_has_prefix(n, "ppt/slides/slide") ||
                  g_str_has_prefix(n, "xl/worksheets/sheet") || EQ(n, "content.xml")))
                continue;
            gboolean tag = FALSE;
            char buf[8192];
            ssize_t read;
            while (remaining && t->len < 524288 &&
                   (read = archive_read_data(a, buf, MIN(remaining, sizeof buf))) > 0) {
                remaining -= read;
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
            if (!remaining) break;
        }
    }
    archive_read_free(a);
    return g_string_free(t, FALSE);
}
// Pin the checked regular file for all decoders, including Poppler.
static char *extract_text(int fd) {
    char *txt = g_malloc0(524289);
    ssize_t n = pread(fd, txt, 524288, 0);
    if (n < 0) { g_free(txt); return NULL; }
    if (n >= 5 && !memcmp(txt, "%PDF-", 5)) {
        g_free(txt);
        S(path) = scratch("txt");
        g_autoptr(GSubprocessLauncher) launcher =
            g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_STDERR_SILENCE);
        int copy = dup(fd);
        if (copy < 0) return NULL;
        g_subprocess_launcher_take_fd(launcher, copy, 3);
        g_autoptr(GSubprocess) proc = g_subprocess_launcher_spawn(
            launcher, NULL, "timeout", "8", "pdftotext", "-enc", "UTF-8",
            "/proc/self/fd/3", path, NULL);
        if (!proc || !g_subprocess_wait_check(proc, NULL, NULL)) {
            g_unlink(path);
            return NULL;
        }
        FILE *f = fopen(path, "rb");
        g_unlink(path);
        if (!f) return NULL;
        txt = g_malloc0(4194305);
        n = fread(txt, 1, 4194304, f);
        fclose(f);
    } else if (n >= 2 && !memcmp(txt, "PK", 2)) {
        g_free(txt);
        return extract_office(fd);
    }
    if (memchr(txt, 0, n)) {
        g_free(txt);
        return NULL;
    }
    return txt;
}
static int build_index(const char *folder, gboolean tree) {
    g_autoptr(GDir) dir = g_dir_open(folder, 0, NULL);
    if (!dir)
        return 1;
    S(path) = search_path();
    sqlite3 *ix = NULL;
    if (sqlite3_open(path, &ix) != SQLITE_OK)
        return 1;
    if (sqlite3_exec(ix,
                     "PRAGMA max_page_count=12288; CREATE VIRTUAL TABLE IF NOT EXISTS docs USING "
                     "fts5(path UNINDEXED,stamp UNINDEXED,body);"
                     "CREATE TABLE IF NOT EXISTS failed(path TEXT PRIMARY KEY,stamp TEXT);BEGIN IMMEDIATE",
                     NULL, NULL, NULL))
        return 1;
    sqlite3_stmt *insert = NULL, *del = NULL, *mark_failed = NULL, *clear_failed = NULL;
    if (sqlite3_prepare_v2(ix, "INSERT INTO docs VALUES(?,?,?)", -1, &insert, NULL) ||
        sqlite3_prepare_v2(ix, "DELETE FROM docs WHERE rowid=?", -1, &del, NULL) ||
        sqlite3_prepare_v2(ix, "INSERT INTO failed(path,stamp) VALUES(?,?)"
                               " ON CONFLICT(path) DO UPDATE SET stamp=excluded.stamp", -1, &mark_failed, NULL) ||
        sqlite3_prepare_v2(ix, "DELETE FROM failed WHERE path=?", -1, &clear_failed, NULL))
        return 1;
    g_autoptr(GHashTable) failed = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    sqlite3_stmt *prior_failed = NULL;
    if (sqlite3_prepare_v2(ix, "SELECT path,stamp FROM failed", -1, &prior_failed, NULL) == SQLITE_OK) {
        while (sqlite3_step(prior_failed) == SQLITE_ROW) {
            const char *fp = (const char *)sqlite3_column_text(prior_failed, 0);
            const char *fs = (const char *)sqlite3_column_text(prior_failed, 1);
            if (fp && fs) g_hash_table_insert(failed, g_strdup(fp), g_strdup(fs));
        }
        sqlite3_finalize(prior_failed);
    }
    // Prefix includes a separator so a refresh of /work never touches /work-old.
    S(prefix) = g_strconcat(folder,EQ(folder,"/") ? "" : "/",NULL);
    sqlite3_stmt *old = NULL;
    if (sqlite3_prepare_v2(ix, "SELECT rowid,path,stamp FROM docs", -1, &old, NULL))
        return 1;
    g_autoptr(GHashTable) unchanged = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    g_autoptr(GArray) stale = g_array_new(FALSE, FALSE, sizeof(sqlite3_int64));
    int step;
    while ((step = sqlite3_step(old)) == SQLITE_ROW) {
        const char *file = (const char *)sqlite3_column_text(old, 1);
        if (!file) continue;
        S(parent) = g_path_get_dirname(file);
        if (!EQ(parent, folder) && !(tree && g_str_has_prefix(file,prefix))) continue;
        GStatBuf st;
        const char *prior = (const char *)sqlite3_column_text(old,2);
        S(current) = !g_lstat(file,&st) && S_ISREG(st.st_mode) && st.st_size<=64*1024*1024
            ? index_version(&st) : NULL;
        if (current && prior && EQ(current,prior)) {
            g_hash_table_add(unchanged, g_strdup(file));
        } else {
            sqlite3_int64 id = sqlite3_column_int64(old, 0);
            g_array_append_val(stale, id);
        }
    }
    sqlite3_finalize(old);
    if (step != SQLITE_DONE) return 1;
    for (guint j = 0; j < stale->len; j++) {
        sqlite3_bind_int64(del, 1, g_array_index(stale, sqlite3_int64, j));
        if (sqlite3_step(del) != SQLITE_DONE) return 1;
        sqlite3_reset(del);
    }
    const char *name;
    int count = 0;
    g_autoptr(GPtrArray) queue = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(queue,g_strdup(folder));
    g_autoptr(GRegex) supported = g_regex_new(
        "\\.(txt|md|pdf|json|csv|xml|html|css|ts|js|yaml|toml|rs|h|c|cpp|java|kt|go|log|py|docx|pptx|xlsx|odt|odp|ods|prism)$",
        G_REGEX_CASELESS|G_REGEX_OPTIMIZE,0,NULL);
    for (guint pos=0; pos<queue->len; ++pos) {
      const char *base = g_ptr_array_index(queue,pos);
      if (pos) {
          g_clear_pointer(&dir,g_dir_close);
          dir = g_dir_open(base,0,NULL);
          if (!dir) continue;
      }
      while ((name = g_dir_read_name(dir)) && (tree || count < 400)) {
        if (*name == '.' || !g_utf8_validate(name, -1, NULL))
            continue;
        S(p) = g_build_filename(base, name, NULL);
        if (g_hash_table_contains(unchanged, p)) continue;
        GStatBuf st;
        if (g_lstat(p,&st)) continue;
        if (tree && S_ISDIR(st.st_mode)) {
            if (queue->len >= 16384) return 1;
            g_ptr_array_add(queue,g_strdup(p));
            continue;
        }
        if (!S_ISREG(st.st_mode) || st.st_size > 64 * 1024 * 1024)
            continue;
        if (!g_regex_match(supported,name,0,NULL)) continue;
        S(version) = index_version(&st);
        const char *last_failed = g_hash_table_lookup(failed, p);
        if (last_failed && EQ(last_failed, version)) continue;
        count++;
        int fd = g_open(p, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0);
        gboolean indexed = FALSE;
        if (fd >= 0) {
            GStatBuf pinned;
            if (!fstat(fd, &pinned) && S_ISREG(pinned.st_mode) && pinned.st_dev == st.st_dev &&
                pinned.st_ino == st.st_ino && pinned.st_size == st.st_size) {
                const char *extension = strrchr(name,'.');
                S(t) = extension && !g_ascii_strcasecmp(extension,".prism")
                    ? index_project(fd,st.st_size) : extract_text(fd);
                close(fd);
                fd = -1;
                S(after) = !g_lstat(p,&pinned) ? index_version(&pinned) : NULL;
                if (t && *t && after && EQ(version,after)) {
                    S(body) = g_utf8_make_valid(t, -1);
                    sqlite3_bind_text(insert, 1, p, -1, SQLITE_TRANSIENT);
                    // SQLite integer reads retain the nanosecond prefix for older clients.
                    sqlite3_bind_text(insert, 2, version, -1, SQLITE_TRANSIENT);
                    sqlite3_bind_text(insert, 3, body, -1, SQLITE_TRANSIENT);
                    if (sqlite3_step(insert) != SQLITE_DONE)
                        return 1;
                    sqlite3_reset(insert);
                    indexed = TRUE;
                }
            }
            if (fd >= 0) close(fd);
        }
        if (indexed) {
            sqlite3_bind_text(clear_failed, 1, p, -1, SQLITE_TRANSIENT);
            sqlite3_step(clear_failed);
            sqlite3_reset(clear_failed);
            g_hash_table_remove(failed, p);
        } else {
            sqlite3_bind_text(mark_failed, 1, p, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(mark_failed, 2, version, -1, SQLITE_TRANSIENT);
            sqlite3_step(mark_failed);
            sqlite3_reset(mark_failed);
            g_hash_table_insert(failed, g_strdup(p), g_strdup(version));
        }
      }
    }
    sqlite3_finalize(insert);
    sqlite3_finalize(del);
    sqlite3_finalize(mark_failed);
    sqlite3_finalize(clear_failed);
    int rc = sqlite3_exec(ix, "COMMIT", NULL, NULL, NULL);
    sqlite3_close(ix);
    return rc;
}

static int index_dir(const char *dir, gboolean tree) {
    S(folder) = g_canonicalize_filename(dir, NULL);
    S(state) = g_build_filename(g_get_user_data_dir(), "prism", NULL);
    if (g_mkdir_with_parents(state, 0700))
        return 1;
    temp = g_dir_make_tmp("prism-search-XXXXXX", NULL);
    if (!temp)
        return 1;
    int rc = build_index(folder,tree);
    g_rmdir(temp);
    return rc;
}
