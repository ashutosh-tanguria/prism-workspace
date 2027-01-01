typedef struct {
    Shell *s;
    W *list, *query, *scope, *hint, *index;
    guint timer;
} Spot;
static gboolean fuzzy(const char *x, const char *query) {
    S(n) = g_utf8_casefold(x, -1);
    S(q) = g_utf8_casefold(query, -1);
    const char *needle = q;
    for (char *p = n; *p && *needle; p++)
        if (*p == *needle)
            needle++;
    return !*needle;
}
static void palette_run(W *w, Shell *s) {
    S(a) = g_strdup(g_object_get_data(G_OBJECT(w), "act"));
    dismiss(w);
    action(s, a);
}
static void result_item(Spot *z, const char *image, const char *name, const char *detail,
                        const char *a) {
    W *w = btn(z->list, NULL, name, palette_run, z->s);
    W *r = box(0, 10);
    gtk_button_set_child(GTK_BUTTON(w), r);
    APP(r, cl(icon(image), "accent"));
    W *b = wide(box(1, 2));
    APP(r, b);
    APP(b, cl(label(name), "filetitle"));
    if (detail) {
        S(shorter) = g_strdup(detail);
        g_strdelimit(shorter, "\n\r\t", ' ');
        APP(b, cl(label(shorter), "mini"));
    }
    APP(r, cl(icon("go-next-symbolic"), "mini"));
    g_object_set_data_full(G_OBJECT(w), "act", g_strdup(a), g_free);
}
static void search_projects(Spot *z,const char *q) {
    // Query visible values only. Do not match pixel data or archived source bytes.
    const char *sql=
        "WITH pages AS (SELECT k,j.key AS idx,j.value AS p FROM state,"
        "json_each(CASE WHEN k LIKE 'Project:%' AND json_valid(v) THEN v END,'$.pages') j WHERE j.type='object'),"
        "items AS (SELECT k,idx,'body' AS where_,p->>'$.body' AS value FROM pages "
        "UNION ALL SELECT k,idx,'notes',p->>'$.notes' FROM pages "
        "UNION ALL SELECT k,idx,'source',p->>'$.sourceUrl' FROM pages "
        "UNION ALL SELECT k,idx,'layer'||o.key,o.value->>'$.text' FROM pages,json_each(p,'$.layers') o WHERE o.type='object' "
        "UNION ALL SELECT k,idx,c.key,c.value FROM pages,json_each(p,'$.cells') c) "
        "SELECT k,idx,where_,substr(value,max(1,instr(lower(value),lower(?1))-36),128) "
        "FROM items WHERE instr(lower(value),lower(?1))>0 LIMIT 35";
    sqlite3_stmt *rows=NULL;
    if (sqlite3_prepare_v2(db,sql,-1,&rows,NULL)!=SQLITE_OK) return;
    sqlite3_bind_text(rows,1,q,-1,SQLITE_TRANSIENT);
    while (sqlite3_step(rows)==SQLITE_ROW) {
        const char *key=(const char*)sqlite3_column_text(rows,0);
        int page=sqlite3_column_int(rows,1);
        const char *loc=(const char*)sqlite3_column_text(rows,2);
        const char *detail=(const char*)sqlite3_column_text(rows,3);
        if (!loc || !detail || strlen(loc)>16 || strchr(loc,':')) continue;
        S(title)=F("%s · %d · %s",key+8,page+1,loc);
        S(act)=F("ProjectHit:%d:%s:%s",page,loc,key);
        result_item(z,"edit-find-symbolic",title,detail,act);
    }
    sqlite3_finalize(rows);
}
static void search_walk(Spot *z, Shell *s, const char *dir, const char *prefix,
                        const char *q, const char *ext, int depth, int *seen, int *hits) {
    if (depth > 6 || *hits >= 35 || *seen >= 12000) return;
    g_autoptr(GDir) d = g_dir_open(dir, 0, NULL);
    if (!d) return;
    const char *n;
    while ((n = g_dir_read_name(d)) && *hits < 35 && (*seen)++ < 12000) {
        if (*n == '.' || !g_utf8_validate(n, -1, NULL)) continue;
        S(rel) = prefix && *prefix ? g_strdup_printf("%s/%s", prefix, n) : g_strdup(n);
        S(full) = g_build_filename(dir, n, NULL);
        GStatBuf st;
        if (g_lstat(full, &st)) continue;
        gboolean folder = S_ISDIR(st.st_mode);
        if (!folder && !S_ISREG(st.st_mode)) continue;
        if (ext && (folder || !g_str_has_suffix(n, ext))) {
            if (!folder) continue;
        }
        gboolean match = !*q || fuzzy(n, q) || fuzzy(rel, q) || strcasestr(rel, q);
        if (match && (!ext || (folder && *q))) {
            S(a) = F("Open:%s", full);
            S(detail) = F("%s%s", rel, folder ? "/" : "");
            result_item(z, folder ? "folder-symbolic" : symbol(n), n, detail, a);
            (*hits)++;
        }
        if (folder && depth < 6 && *hits < 35) search_walk(z, s, full, rel, q, ext, depth + 1, seen, hits);
    }
}
static gboolean search_refresh(void *x) {
    Spot *z = x;
    z->timer = 0;
    Shell *s = z->s;
    int mode = gtk_drop_down_get_selected(GTK_DROP_DOWN(z->scope));
    const char *text = TXT(z->query);
    clear(z->list);
    gtk_widget_set_visible(z->index, mode == 2);
    gtk_label_set_text(GTK_LABEL(z->hint),
                       mode == 2
                           ? "Local index • visible subfolders included • scanned pages need OCR"
                       : mode == 1 ? "This folder and subfolders • filename and relative path matches"
                                   : "Filter with ext:pdf, type:md, name:lecture or a relative path");
    g_auto(GStrv) words = g_strsplit(text, " ", -1);
    GString *phrase = g_string_new("");
    const char *ext = NULL;
    for (int i = 0; words[i]; i++) {
        char *t = words[i];
        if (g_str_has_prefix(t, "type:") || g_str_has_prefix(t, "ext:")) {
            ext = strchr(t, ':') + 1;
            continue;
        }
        if (g_str_has_prefix(t, "name:"))
            t += 5;
        if (phrase->len)
            g_string_append_c(phrase, ' ');
        g_string_append(phrase, t);
    }
    S(q) = g_string_free(phrase, FALSE);
    int hits = 0;
    if ((mode==0 || mode==4) && *q && !ext) search_projects(z,q);
    if (mode >= 6 || (mode == 0 && *q && !ext)) {
        const char *queries[] = {
            "SELECT k,v FROM state WHERE k LIKE 'Note:%' AND (instr(lower(v),lower(?1)) OR "
            "instr(lower(k),lower(?1))) LIMIT 25",
            "WITH boards AS (SELECT k, CASE WHEN json_valid(v) THEN v END AS data FROM state WHERE k LIKE 'Space:%'),"
            "parts AS (SELECT k,j.value->>'$.id' AS id,trim(coalesce(j.value->>'$.prismCollection','')||' '||coalesce(j.value->>'$.title','')||' '||"
            "coalesce(j.value->>'$.file',j.value->>'$.text','')) AS detail FROM boards,json_each(data,'$.nodes') j WHERE j.type='object' "
            "UNION ALL SELECT k,j.value->>'$.toNode',j.value->>'$.label' FROM boards,json_each(data,'$.edges') j WHERE j.type='object') "
            "SELECT k,detail,id FROM parts WHERE detail<>'' AND instr(lower(detail),lower(?1)) LIMIT 25",
            "SELECT k,json_extract(j.value,'$[0].note') AS detail FROM state,json_each(CASE WHEN k "
            "LIKE 'ink:%' AND json_valid(v) THEN v END) j WHERE detail IS NOT NULL AND "
            "instr(lower(detail),lower(?1)) LIMIT 25"};
        for (int n = 0; n < 3; n++) {
            if (mode && mode != 6 + n)
                continue;
            sqlite3_stmt *rows = NULL;
            if (sqlite3_prepare_v2(db, queries[n], -1, &rows, NULL) != SQLITE_OK)
                continue;
            sqlite3_bind_text(rows, 1, q, -1, SQLITE_TRANSIENT);
            while (sqlite3_step(rows) == SQLITE_ROW) {
                const char *key = (const char *)sqlite3_column_text(rows, 0),
                           *detail = (const char *)sqlite3_column_text(rows, 1);
                S(path) = g_strdup(n == 2 ? key + 4 : key);
                int page = 0;
                if (n == 2) {
                    for (int j = 0; j < 3; j++) {
                        char *sep = strrchr(path, ':');
                        if (!sep) {
                            page = 0;
                            break;
                        }
                        if (!j)
                            page = atoi(sep + 1);
                        *sep = 0;
                    }
                    if (page < 1 || !g_path_is_absolute(path))
                        continue;
                    GStatBuf st;
                    if (g_stat(path, &st))
                        continue;
                    S(expected) =
                        F("ink:%s:%ld:%ld:%d", path, (long)st.st_size, (long)st.st_mtime, page);
                    if (!EQ(key, expected))
                        continue;
                }
                S(name) = g_path_get_basename(path);
                S(title) = page ? F("%s · page %d", name, page) : g_strdup(name);
                const char *id=n==1?(const char *)sqlite3_column_text(rows,2):NULL;
                S(act) = id && *id ? F("CardHit:%zu:%s%s",strlen(id),id,path) :
                    page ? F("Annotation:%d:%s", page, path) : F("Open:%s", path);
                result_item(z, "edit-find-symbolic", title, detail, act);
            }
            sqlite3_finalize(rows);
        }
        if (mode)
            return FALSE;
    }
    if (mode == 3) {
        Doc *d = current(s);
        if (d && d->view && *q) {
            S(body) = content(d);
            g_auto(GStrv) lines = g_strsplit(body, "\n", 50000);
            for (int j = 0; lines[j] && hits < 30; j++)
                if (strcasestr(lines[j], q)) {
                    S(t) = F("Line %d", j + 1);
                    S(a) = F("Line:%d", j);
                    result_item(z, "edit-find-symbolic", t, lines[j], a);
                    hits++;
                }
        } else if (d && d->path && *q) {
            S(pkey) = F("Project:%s", d->path);
            S(skey) = F("Space:%s", d->path);
            const char *sql =
                "WITH pages AS (SELECT k,j.key AS idx,j.value AS p FROM state,"
                "json_each(CASE WHEN k=?1 AND json_valid(v) THEN v END,'$.pages') j WHERE j.type='object'),"
                "items AS (SELECT idx,'body' AS where_,p->>'$.body' AS value FROM pages "
                "UNION ALL SELECT idx,'notes',p->>'$.notes' FROM pages "
                "UNION ALL SELECT idx,'layer'||o.key,o.value->>'$.text' FROM pages,json_each(p,'$.layers') o WHERE o.type='object' "
                "UNION ALL SELECT idx,c.key,c.value FROM pages,json_each(p,'$.cells') c) "
                "SELECT idx,where_,substr(value,max(1,instr(lower(value),lower(?2))-36),128) "
                "FROM items WHERE instr(lower(value),lower(?2))>0 LIMIT 30";
            sqlite3_stmt *rows = NULL;
            if (sqlite3_prepare_v2(db, sql, -1, &rows, NULL) == SQLITE_OK) {
                sqlite3_bind_text(rows, 1, pkey, -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(rows, 2, q, -1, SQLITE_TRANSIENT);
                while (sqlite3_step(rows) == SQLITE_ROW && hits < 30) {
                    int page = sqlite3_column_int(rows, 0);
                    const char *loc = (const char *)sqlite3_column_text(rows, 1);
                    const char *detail = (const char *)sqlite3_column_text(rows, 2);
                    if (!loc || !detail) continue;
                    S(t) = F("Page %d · %s", page + 1, loc);
                    S(act) = F("ProjectHit:%d:%s:%s", page, loc, pkey);
                    result_item(z, "edit-find-symbolic", t, detail, act);
                    hits++;
                }
                sqlite3_finalize(rows);
            }
            const char *ssql =
                "SELECT j.value->>'$.id',trim(coalesce(j.value->>'$.prismCollection','')||' '||"
                "coalesce(j.value->>'$.title','')||' '||coalesce(j.value->>'$.file',j.value->>'$.text','')) AS detail "
                "FROM state,json_each(CASE WHEN k=?1 AND json_valid(v) THEN v END,'$.nodes') j "
                "WHERE j.type='object' AND instr(lower(detail),lower(?2))>0 LIMIT 30";
            if (sqlite3_prepare_v2(db, ssql, -1, &rows, NULL) == SQLITE_OK) {
                sqlite3_bind_text(rows, 1, skey, -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(rows, 2, q, -1, SQLITE_TRANSIENT);
                while (sqlite3_step(rows) == SQLITE_ROW && hits < 30) {
                    const char *id = (const char *)sqlite3_column_text(rows, 0);
                    const char *detail = (const char *)sqlite3_column_text(rows, 1);
                    if (!detail) continue;
                    S(act) = id && *id ? F("CardHit:%zu:%s%s", strlen(id), id, d->path) : F("Open:%s", d->path);
                    result_item(z, "edit-find-symbolic", "Space card", detail, act);
                    hits++;
                }
                sqlite3_finalize(rows);
            }
            if (!hits && d->pdf)
                result_item(z, "edit-find-symbolic", "Search PDF text", "Search the current document only", "Find PDF");
        } else if (d && d->pdf) {
            result_item(z, "edit-find-symbolic", "Search PDF text", "Search the current document only",
                        "Find PDF");
        } else
            gtk_label_set_text(GTK_LABEL(z->hint), "Open a document, project, space or PDF and enter a search term");
        return FALSE;
    }
    if ((mode == 0 || mode == 5) && !ext) {
        const char *items[] = {"Create     Ctrl+N",
                               "Open files     Ctrl+O",
                               "Open folder",
                               "New space",
                               "New note",
                               "Convert     Ctrl+Shift+E",
                               "Collect     Ctrl+J",
                               "Shelf",
                               "Connect",
                               "Settings     Ctrl+,",
                               "Pure     F9",
                               "Focus",
                               "Normal",
                               "Fullscreen     F11",
                               "Sidebar     F6",
                               "File browser     F7",
                               "Inspector     F8",
                               "Tab bar     F4",
                               "Toolbar     F3",
                               "Status bar     F2",
                               "Save     Ctrl+S",
                               "Find     Ctrl+F",
                               "New window     Ctrl+Shift+N",
                               "Duplicate tab",
                               "Pin / unpin",
                               "Close     Ctrl+W",
                               "Reopen",
                               "Save workspace",
                               "Open workspace",
                               "Copy path",
                               "Reveal",
                               "External",
                               "New folder",
                               "Rename",
                               "Copy",
                               "Cut",
                               "Paste",
                               "Hidden files",
                               "Trash selected",
                               "Grid / list",
                               "Compress to ZIP",
                               "Extract archive",
                               "Cancel jobs",
                               "Discard changes",
                               "Light / dark",
                               "Favorite",
                               NULL};
        for (int i = 0; items[i]; i++) {
            S(a) = g_strdup(items[i]);
            char *space = strstr(a, "     ");
            if (space)
                *space = 0;
            if (!fuzzy(a, q))
                continue;
            if ((EQ(a, "Rename") || EQ(a, "Copy") || EQ(a, "Cut") || EQ(a, "Trash selected") ||
                 EQ(a, "Compress to ZIP") || EQ(a, "Extract archive")) && !selected(s))
                continue;
            Doc *d = current(s);
            if ((EQ(a, "Save") || EQ(a, "Discard changes")) && (!d || !d->dirty))
                continue;
            if (EQ(a, "Find") && (!d || (!d->view && !d->pdf)))
                continue;
            if ((EQ(a, "Convert") || EQ(a, "Collect") || EQ(a, "Close") || EQ(a, "Duplicate tab") ||
                 EQ(a, "Pin / unpin") || EQ(a, "External") || EQ(a, "Copy path") || EQ(a, "Reveal")) &&
                !d)
                continue;
            result_item(z, "system-run-symbolic", a, space ? space + 5 : NULL, a);
        }
        for (int i = 0; themes[i]; i++)
            if (fuzzy(themes[i], q)) {
                S(a) = F("Theme:%d", i);
                result_item(z, "applications-graphics-symbolic", themes[i], "Appearance", a);
            }
    }
    if (mode == 0 || mode == 1) {
        for (int i = 0; i < gtk_notebook_get_n_pages(GTK_NOTEBOOK(s->tabs)); i++) {
            Doc *d =
                g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(s->tabs), i)), "doc");
            if (fuzzy(d->path, q)) {
                S(a) = F("Tab:%d", i);
                S(n) = g_path_get_basename(d->path);
                result_item(z, symbol(d->path), n, "Switch tab", a);
            }
        }
        if (mode == 1 || *q || ext) {
            int seen = 0;
            search_walk(z, s, s->folder, "", q, ext, 0, &seen, &hits);
        }
    }
    if ((mode == 0 || mode == 4) && !ext) {
        sqlite3_stmt *r = NULL;
        sqlite3_prepare_v2(db,
                           "SELECT k,v FROM state WHERE k LIKE 'Project:%' OR k LIKE 'Space:%' OR k "
                           "LIKE 'Note:%' OR k LIKE "
                           "'workspace:%' OR k LIKE 'recent:%' ORDER BY rowid DESC LIMIT 150",
                           -1, &r, NULL);
        while (sqlite3_step(r) == SQLITE_ROW) {
            const char *k = (const char *)sqlite3_column_text(r, 0);
            const char *v = (const char *)sqlite3_column_text(r, 1);
            if (mode == 0 && *q && (g_str_has_prefix(k, "Note:") || g_str_has_prefix(k, "Space:")))
                continue;
            if (g_str_has_prefix(k, "recent:") && mode == 4)
                continue;
            if (!fuzzy(k, q) && (g_str_has_prefix(k, "Project:") || !strcasestr(v, q)))
                continue;
            S(a) = g_str_has_prefix(k, "workspace:")
                       ? F("Workspace:%s", k + 10)
                       : F("Open:%s", g_str_has_prefix(k, "recent:") ? k + 7 : k);
            S(n) = g_path_get_basename(k);
            result_item(z, "view-grid-symbolic", n, "Local library", a);
        }
        sqlite3_finalize(r);
    }
    if ((mode == 0 || mode == 2) && *q) {
        S(file) = search_path();
        sqlite3 *ix = NULL;
        if (sqlite3_open_v2(file, &ix, SQLITE_OPEN_READONLY, NULL) == SQLITE_OK) {
            sqlite3_stmt *r = NULL;
            sqlite3_prepare_v2(ix,
                               "SELECT path,snippet(docs,2,'‹','›','…',12),stamp FROM docs WHERE docs "
                               "MATCH ? ORDER BY rank LIMIT 60",
                               -1, &r, NULL);
            if (r) {
                g_strdelimit(q, "\"", ' ');
                S(needle) = F("\"%s\"*", g_strstrip(q));
                sqlite3_bind_text(r, 1, needle, -1, SQLITE_TRANSIENT);
                while (sqlite3_step(r) == SQLITE_ROW) {
                    const char *p = (const char *)sqlite3_column_text(r, 0);
                    GStatBuf st;
                    if (!p || (ext && !g_str_has_suffix(p, ext)) || g_lstat(p, &st) || !S_ISREG(st.st_mode))
                        continue;
                    S(version) = index_version(&st);
                    const char *stamp = (const char *)sqlite3_column_text(r,2);
                    if (!stamp || !EQ(stamp,version)) continue;
                    S(n) = g_path_get_basename(p);
                    S(a) = F("Match:%zu:%s%s", strlen(q), q, p);
                    result_item(z, symbol(p), n, (const char *)sqlite3_column_text(r, 1), a);
                }
                sqlite3_finalize(r);
            }
        }
        sqlite3_close(ix);
    }
    if (!CHILD(z->list))
        APP(z->list,
            pad(title(mode == 2 ? "No indexed matches. Select a folder to index." : "No results",
                      "muted"),
                16));
    return FALSE;
}
static void schedule_search(W *w, Spot *z) {
    if (z->timer)
        g_source_remove(z->timer);
    z->timer = g_timeout_add(110, search_refresh, z);
}
static void scope_change(W *w, GParamSpec *p, Spot *z) { schedule_search(NULL, z); }
static void spot_free(void *data) {
    Spot *z = data;
    if (z->timer)
        g_source_remove(z->timer);
    g_free(z);
}
static void palette_enter(W *w, Spot *z) {
    if (z->timer) {
        g_source_remove(z->timer);
        search_refresh(z);
    }
    if (CHILD(z->list))
        gtk_widget_activate(CHILD(z->list));
}
static void index_done(GtkNativeDialog *n, int response, Shell *s) {
    if (response == GTK_RESPONSE_ACCEPT) {
        g_autoptr(GFile) f = gtk_file_chooser_get_file(GTK_FILE_CHOOSER(n));
        S(p) = g_file_get_path(f);
        if (p)
            job(s, NULL, "index", "Local search index", (char *[]){p, "tree", NULL}, NULL);
    }
    g_object_unref(n);
}
static void index_choose(W *w, Spot *z) {
    Shell *s = z->s;
    GtkFileChooserNative *n =
        gtk_file_chooser_native_new("Index visible files and subfolders locally", GTK_WINDOW(s->win),
                                    GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER, "Index locally", "Cancel");
    ON(n, "response", index_done, s);
    dismiss(w);
    gtk_native_dialog_show(GTK_NATIVE_DIALOG(n));
}
static void palette(Shell *s) {
    W *b = dialog(s, "PRISM Spotlight", 588, 490);
    Spot *z = g_new0(Spot, 1);
    z->s = s;
    g_object_set_data_full(G_OBJECT(b), "spot", z, spot_free);
    W *r = box(0, 9);
    APP(b, r);
    APP(r, icon("edit-find-symbolic"));
    z->query = wide(entry("Search files, spaces and actions…"));
    APP(r, z->query);
    const char *modes[] = {"Everything", "File names", "In files",       "Current file", "Spaces",
                           "Commands",   "Notes",      "Canvas objects", "Annotations",  NULL};
    z->scope = gtk_drop_down_new_from_strings(modes);
    APP(r, z->scope);
    z->hint = cl(label(""), "mini");
    APP(b, z->hint);
    z->index = btn(b, NULL, "Index folder and subfolders…", index_choose, z);
    z->list = box(1, 2);
    APP(b, scroll(z->list));
    ON(z->scope, "notify::selected", scope_change, z);
    ON(z->query, "changed", schedule_search, z);
    ON(z->query, "activate", palette_enter, z);
    search_refresh(z);
    gtk_widget_grab_focus(z->query);
}
