static GtkTextBuffer *buffer(Doc *d) { return gtk_text_view_get_buffer(GTK_TEXT_VIEW(d->view)); }
static char *content(Doc *d) {
    GtkTextIter a, b;
    gtk_text_buffer_get_bounds(buffer(d), &a, &b);
    return gtk_text_buffer_get_text(buffer(d), &a, &b, FALSE);
}
static char *etag(const char *path) {
    g_autoptr(GFile) f = g_file_new_for_path(path);
    g_autoptr(GFileInfo) i = g_file_query_info(f, G_FILE_ATTRIBUTE_ETAG_VALUE, 0, NULL, NULL);
    return i ? g_strdup(g_file_info_get_etag(i)) : NULL;
}
static void clear_draft(Doc *d) {
    if (d->draft) {
        g_source_remove(d->draft);
        d->draft = 0;
    }
    if (!d->draftkey)
        return;
    char *sql = sqlite3_mprintf("DELETE FROM state WHERE k=%Q", d->draftkey);
    sqlite3_exec(db, sql, NULL, NULL, NULL);
    sqlite3_free(sql);
}
static gboolean backup_text(void *data) {
    Doc *d = data;
    d->draft = 0;
    if (!d->dirty)
        return FALSE;
    S(t) = content(d);
    if (strlen(t) <= 4 * 1024 * 1024)
        put(d->draftkey, t);
    return FALSE;
}
static void recover(W *w, Doc *d) {
    S(t) = get(d->draftkey, NULL);
    if (!t)
        return;
    gtk_text_buffer_set_text(buffer(d), t, -1);
    gtk_widget_hide(w);
    msg(d->s, "Recovered • compare with disk before saving");
}
static void changed(GtkTextBuffer *b, Doc *d) {
    d->serial = ++sequence;
    d->dirty = TRUE;
    if (d->draft)
        g_source_remove(d->draft);
    d->draft = g_timeout_add(850, backup_text, d);
    cl(d->title, "dirty");
}
static void save(Doc *d) {
    if (!d || !d->view || !d->dirty)
        return;
    S(text) = content(d);
    if (EQ(d->kind, "Note")) {
        if (!put(d->path, text)) {
            msg(d->s, "Save failed • check available storage");
            return;
        }
    } else {
        GStatBuf st;
        S(now) = etag(d->path);
        if (g_lstat(d->path, &st) || !S_ISREG(st.st_mode) || st.st_nlink != 1 || !d->stamp ||
            !EQ(now, d->stamp)) {
            msg(d->s, "File moved, linked or changed externally • Save blocked");
            return;
        }
        g_autoptr(GFile) f = g_file_new_for_path(d->path);
        GError *e = NULL;
        char *next = NULL;
        if (!g_file_replace_contents(f, text, strlen(text), d->stamp, FALSE, G_FILE_CREATE_NONE, &next,
                                     NULL, &e)) {
            msg(d->s, e->message);
            g_error_free(e);
            return;
        }
        g_free(d->stamp);
        d->stamp = next;
    }
    clear_draft(d);
    d->dirty = FALSE;
    gtk_widget_remove_css_class(d->title, "dirty");
    msg(d->s, "Saved locally");
}
static void free_doc(void *x) {
    Doc *d = x;
    if (d->draft)
        g_source_remove(d->draft);
    g_free(d->draftkey);
    g_free(d->path);
    g_free(d->kind);
    g_free(d->pdf);
    g_free(d->stamp);
    g_clear_object(&d->original);
    if (d->cache)
        g_hash_table_unref(d->cache);
    g_free(d);
}
static void flow_flush(Doc *);
static void close_doc(W *w, Doc *d) {
    if (d->pin) {
        msg(d->s, "Unpin this tab first");
        return;
    }
    if (d->dirty) {
        msg(d->s, "Save changes with Ctrl+S or choose Discard changes in Ctrl+K");
        return;
    }
    if (d->s->quick == d)
        d->s->quick = NULL;
    flow_flush(d);
    cancel(d->s, d);
    if (pref("history", 1))
        put("closed", d->path);
    GtkNotebook *n = GTK_NOTEBOOK(d->s->tabs);
    Shell *shell = d->s;
    gtk_notebook_remove_page(n, gtk_notebook_page_num(n, d->root));
    if (!gtk_notebook_get_n_pages(n))
        page_view(shell, "Home");
}
static Doc *tab(Shell *s, const char *path, const char *kind) {
    Doc *d = g_new0(Doc, 1);
    d->s = s;
    d->path = g_strdup(path);
    d->kind = g_strdup(kind);
    d->serial = ++sequence;
    d->number = 1;
    d->zoom = 1;
    d->root = box(1, 0);
    g_object_set_data_full(G_OBJECT(d->root), "doc", d, free_doc);
    d->bar = cl(box(0, 4), "bar");
    APP(d->root, d->bar);
    W *b = box(0, 6);
    S(name) = g_path_get_basename(path);
    d->title = label(name);
    gtk_label_set_width_chars(GTK_LABEL(d->title), MIN(16, g_utf8_strlen(name, -1)));
    gtk_label_set_max_width_chars(GTK_LABEL(d->title), 23);
    APP(b, gtk_image_new_from_icon_name(symbol(path)));
    APP(b, d->title);
    btn(b, "window-close-symbolic", "Close", close_doc, d);
    GtkNotebook *n = GTK_NOTEBOOK(s->tabs);
    int i = gtk_notebook_append_page(n, d->root, b);
    gtk_notebook_set_tab_reorderable(n, d->root, TRUE);
    gtk_notebook_set_current_page(n, i);
    if (pref("history", 1) && !EQ(kind, "Extracted")) {
        S(k) = F("recent:%s", path);
        put(k, path);
        recent(s);
    }
    page_view(s, "Tabs");
    inspect(s);
    return d;
}
static void replace_all(W *w, Doc *d) {
    W *find = CHILD(d->extra), *rep = NEXT(find), *regex = NEXT(rep);
    if (!*TXT(find))
        return;
    g_autoptr(GtkSourceSearchSettings) set = gtk_source_search_settings_new();
    gtk_source_search_settings_set_search_text(set, TXT(find));
    gtk_source_search_settings_set_wrap_around(set, TRUE);
    gtk_source_search_settings_set_regex_enabled(set,
                                                 gtk_check_button_get_active(GTK_CHECK_BUTTON(regex)));
    g_autoptr(GtkSourceSearchContext) c =
        gtk_source_search_context_new(GTK_SOURCE_BUFFER(buffer(d)), set);
    GtkTextIter a, b, end;
    gtk_text_buffer_get_iter_at_mark(buffer(d), &end, gtk_text_buffer_get_insert(buffer(d)));
    if (w == find || EQ(gtk_widget_get_tooltip_text(w), "Next match")) {
        if (gtk_source_search_context_forward(c, &end, &a, &b, NULL)) {
            gtk_text_buffer_select_range(buffer(d), &b, &a);
            gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(d->view), &a, .1, FALSE, 0, 0);
        } else
            msg(d->s, "No match or invalid expression");
    } else if (!gtk_source_search_context_replace_all(c, TXT(rep), -1, NULL))
        msg(d->s, "No replacement made");
}
static void search_toggle(W *w, Doc *d) {
    gtk_widget_set_visible(d->extra, !gtk_widget_get_visible(d->extra));
    gtk_widget_grab_focus(CHILD(d->extra));
}
static void wrap(W *w, Doc *d) {
    GtkTextView *t = GTK_TEXT_VIEW(d->view);
    gtk_text_view_set_wrap_mode(t, gtk_text_view_get_wrap_mode(t) ? GTK_WRAP_NONE : GTK_WRAP_WORD_CHAR);
}
static void editor(Doc *d, const char *text, gboolean editable) {
    W *v = d->view = gtk_source_view_new();
    GtkSourceView *sv = GTK_SOURCE_VIEW(v);
    gtk_source_view_set_show_line_numbers(sv, TRUE);
    gtk_source_view_set_auto_indent(sv, TRUE);
    gtk_source_view_set_tab_width(sv, 4);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(v), TRUE);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(v), 15);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(v), 14);
    gtk_text_view_set_editable(GTK_TEXT_VIEW(v), editable);
    GtkSourceLanguage *l = gtk_source_language_manager_guess_language(
        gtk_source_language_manager_get_default(), EQ(d->kind, "Note") ? "note.md" : d->path, NULL);
    GtkSourceBuffer *b = GTK_SOURCE_BUFFER(buffer(d));
    if (l)
        gtk_source_buffer_set_language(b, l);
    gboolean dark = FALSE;
    g_object_get(gtk_settings_get_default(), "gtk-application-prefer-dark-theme", &dark, NULL);
    gtk_source_buffer_set_style_scheme(
        b, gtk_source_style_scheme_manager_get_scheme(gtk_source_style_scheme_manager_get_default(),
                                                      dark ? "Adwaita-dark" : "Adwaita"));
    gtk_text_buffer_set_text(buffer(d), text, -1);
    if (editable) {
        d->draftkey = F("draft:%s", d->path);
        S(t) = get(d->draftkey, NULL);
        if (t && !EQ(t, text))
            btn(d->bar, NULL, "Recover edits", recover, d);
        ON(buffer(d), "changed", changed, d);
        cmd(d->bar, d->s, "document-save-symbolic", "Save   Ctrl+S", "Save");
    }
    btn(d->bar, "edit-find-symbolic", "Find   Ctrl+F", search_toggle, d);
    btn(d->bar, "format-justify-left-symbolic", "Wrap", wrap, d);
    if (editable && g_str_has_suffix(d->path, ".json"))
        btn(d->bar, NULL, "Format JSON", format_buffer, d);
    if (editable && (g_str_has_suffix(d->path, ".md") || EQ(d->kind, "Note")))
        btn(d->bar, NULL, "Preview", markdown, d);
    APP(d->bar, wide(label(l ? gtk_source_language_get_name(l) : d->kind)));
    APP(d->bar, cl(label(editable ? "UTF-8" : "Read only"), "dim-label"));
    W *f = d->extra = pad(box(0, 5), 6);
    APP(d->root, f);
    W *e = entry("Find");
    APP(f, wide(e));
    ON(e, "activate", replace_all, d);
    APP(f, entry("Replacement"));
    APP(f, gtk_check_button_new_with_label("Regex"));
    btn(f, "go-down-symbolic", "Next match", replace_all, d);
    if (editable)
        btn(f, NULL, "Replace all", replace_all, d);
    gtk_widget_hide(f);
    APP(d->root, scroll(v));
}
static void read_editor(Doc *d, const char *path) {
    S(initial) = etag(path);
    g_autoptr(GFile) file = g_file_new_for_path(path);
    g_autoptr(GFileInputStream) in = g_file_read(file, NULL, NULL);
    if (!in) {
        msg(d->s, "Unable to read file");
        return;
    }
    g_autofree char *t = g_malloc0(2097154);
    gsize n = 0;
    if (!g_input_stream_read_all(G_INPUT_STREAM(in), t, 2097153, &n, NULL, NULL)) {
        msg(d->s, "Read failed");
        return;
    }
    gboolean valid = g_utf8_validate(t, n, NULL);
    S(clean) = g_utf8_make_valid(t, n);
    d->stamp = g_strdup(initial);
    editor(d, clean, valid && n <= 2097152 && EQ(d->kind, "Text"));
    if (n > 2097152)
        msg(d->s, "Large file • first 2 MiB only");
    if (!valid)
        msg(d->s, "Invalid UTF-8 • read-only preview");
}
#include "reading.h"
static void zoom(W *w, Doc *d) { zoom_step(d, GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "dir"))); }
static void pdf_index(Doc *);
static void show_pic(Doc *d, const char *path) {
    g_clear_object(&d->original);
    d->original = gdk_texture_new_from_filename(path, NULL);
    if (!d->original) {
        msg(d->s, "Cannot decode rendered image");
        return;
    }
    reader_invert(d);
    zoom_apply(d);
    if (d->pdf && pref("history", 1)) {
        S(key) = reading_key(d, "reading");
        num(key, d->number);
    }
    ink_read(d);
    if (d->pdf && d->cache && !g_hash_table_contains(d->cache, GINT_TO_POINTER(d->number))) {
        if (g_hash_table_size(d->cache) >= 12) {
            // Evict a single distant page; retain the rest of the working set.
            GHashTableIter iter; gpointer key, victim = NULL; int distance = -1;
            g_hash_table_iter_init(&iter, d->cache);
            while (g_hash_table_iter_next(&iter, &key, NULL)) {
                int gap = abs(GPOINTER_TO_INT(key) - d->number);
                if (gap > distance) { distance = gap; victim = key; }
            }
            if (victim) g_hash_table_remove(d->cache, victim);
        }
        g_hash_table_insert(d->cache, GINT_TO_POINTER(d->number), g_strdup(path));
    }
    if (d->pdf) {
        S(t) = d->count ? F("%d / %d", d->number, d->count) : F("%d", d->number);
        gtk_label_set_text(GTK_LABEL(d->page), t);
        if (current(d->s) == d)
            gtk_label_set_text(GTK_LABEL(d->s->folio), t);
    }
    flow_default(d);
    if (d->pdf && d->text) pdf_index(d);
}
static void delete_cache(void *data) {
    g_unlink(data);
    g_free(data);
}
static void reset_selection(Doc *);
static void render(Doc *d) {
    flow_single(d);
    Ink *ink = d->ink;
    if (ink) {
        ink_cancel(NULL, NULL, ink);
        g_clear_pointer(&ink->lines, json_object_put);
        ink->w = ink->h = 0;
    }
    reset_selection(d);
    g_clear_object(&d->original);
    gtk_picture_set_paintable(GTK_PICTURE(d->pic), NULL);
    cancel(d->s, d);
    d->serial = ++sequence;
    if (!d->cache)
        d->cache = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, delete_cache);
    const char *cached = g_hash_table_lookup(d->cache, GINT_TO_POINTER(d->number));
    if (cached) {
        show_pic(d, cached);
        if (!d->count) {
            S(count) = scratch("count");
            job(d->s, d, "geometry", count, (char *[]){d->pdf, NULL}, page_count);
        }
        return;
    }
    S(out) = scratch("png");
    S(n) = F("%d", d->number);
    job(d->s, d, "render", out, (char *[]){d->pdf, n, NULL}, show_pic);
    if (!d->count) {
        S(count) = scratch("count");
        job(d->s, d, "geometry", count, (char *[]){d->pdf, NULL}, page_count);
    }
}
static void office_ready(Doc *d, const char *path) {
    g_free(d->pdf);
    d->pdf = g_strdup(path);
    if (pref("history",1) && d->number<=1) {
        S(k)=reading_key(d,"reading");
        d->number=MAX(1,pref(k,1));
    }
    if (d->engine_error) gtk_widget_hide(d->engine_error);
    render(d);
}
static void turn_page(Doc *d, int dir) {
    Flow *f = d->flow;
    if (f && f->columns) {
        flow_jump(f, d->number + dir);
        return;
    }
    int n = d->number + dir;
    if (d->pdf && n >= 1 && (!d->count || n <= d->count)) {
        d->number = n;
        render(d);
    }
}
static void page(W *w, Doc *d) {
    turn_page(d, EQ(gtk_widget_get_tooltip_text(w), "Previous") ? -1 : 1);
}
#include "pdf_text.h"
static void reset_selection(Doc *d) {
    PdfText *t = d->text;
    if (t && t->loading) { t->loading = FALSE; t->remaining = 0; }
    if (t && t->first >= 0 && word(t, t->first)->page != d->number)
        pdf_clear(t);
}
static void office_retry(W *w, Doc *d) {
    if (d->pdf) return;
    if (d->engine_error) gtk_widget_hide(d->engine_error);
    cancel(d->s, d);
    d->serial = ++sequence;
    S(out) = scratch("pdf");
    job(d->s, d, "office", out, (char *[]){d->path, NULL}, office_ready);
}
static void slide_preview_ready(Doc *d, const char *path) {
    office_ready(d, path);
    msg(d->s, "Native slide preview • Links are inactive. Check complex diagrams against the original.");
}
static void slide_preview_open(W *w, Doc *d) {
    if (d->pdf) return;
    cancel(d->s, d);
    d->serial = ++sequence;
    S(out) = scratch("pdf");
    job(d->s, d, "slide-preview", out, (char *[]){d->path, NULL}, slide_preview_ready);
}
static void native_ready(Doc *d, const char *path) {
    if (g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
        project_open(d->s, path, d->path);
        g_unlink(path);
        msg(d->s, "Editable copy • Check formatting and missing objects • Original unchanged");
    }
    if (!d->pdf)
        office_retry(NULL, d);
}
static void native_edit(W *w, Doc *d) {
    if (!d->pdf) {
        cancel(d->s, d);
        d->serial = ++sequence;
    }
    S(path) = scratch("prism");
    job(d->s, d, g_object_get_data(G_OBJECT(w),"archive") ? "office-archive" : "office-import", path, (char *[]){d->path, NULL}, native_ready);
}
static void picture(Doc *d) {
    W *b = d->bar;
    gboolean pdf = !EQ(d->kind, "Image");
    if (pdf) {
        btn(b, "view-list-symbolic", "Pages", pages_toggle, d);
        cmd(b, d->s, "edit-find-symbolic", "Find PDF text", "Find PDF");
        btn(b, "go-previous-symbolic", "Previous", page, d);
        d->page = label("1");
        APP(b, d->page);
        btn(b, "go-next-symbolic", "Next", page, d);
    }
    APP(b, wide(label("")));
    for (int i = -1; i < 2; i++) {
        W *z = btn(b,
                   i == 0  ? "zoom-fit-best-symbolic"
                   : i > 0 ? "zoom-in-symbolic"
                           : "zoom-out-symbolic",
                   i == 0 ? "Fit" : "Zoom", zoom, d);
        g_object_set_data(G_OBJECT(z), "dir", GINT_TO_POINTER(i));
    }
    APP(b, wide(label("")));
    cmd(b, d->s, NULL, EQ(d->kind,"Office") ? "Export PDF" : pdf ? "PDF Studio" : "Convert", "Convert");
    btn(b, "document-new-symbolic", "Design a raster copy with ink", design_copy, d);
    d->pic = gtk_picture_new();
    gtk_picture_set_content_fit(GTK_PICTURE(d->pic), GTK_CONTENT_FIT_CONTAIN);
    d->scroll = cl(scroll(pad(d->surface = ink_overlay(d), d->s->zen ? 0 : 14)), "paper");
    gtk_widget_set_focusable(d->scroll, TRUE);
    single_gestures(d);
    reader_options(b, d->s, pdf);
    ON(gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(d->scroll)), "notify::page-size",
       resized_reader, d);
    ON(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(d->scroll)), "notify::page-size",
       resized_reader, d);
    W *r = box(0, 0);
    APP(d->root, grow(r));
    d->strip = pad(box(1, 6), 6);
    gtk_widget_hide(d->strip);
    APP(r, d->strip);
    W *frame = ink_frame(d);
    APP(r, wide(frame));
    if (pdf) {
        pdf_attach(d, frame);
        flow_attach(d, r, frame);
    }
    gtk_widget_grab_focus(d->scroll);
    if (EQ(d->kind, "Office")) {
        S(lower) = g_ascii_strdown(d->path, -1);
        if (g_str_has_suffix(lower, ".docx") || g_str_has_suffix(lower, ".pptx") ||
            g_str_has_suffix(lower, ".xlsx") || g_str_has_suffix(lower, ".ppt") ||
            g_regex_match_simple("\\.od[pts]$", lower, 0, 0)) {
            gboolean legacy = g_str_has_suffix(lower, ".ppt");
            gboolean odf = g_regex_match_simple("\\.od[pts]$", lower, 0, 0);
            W *edit = btn(b, NULL, odf ? "Edit content copy" : legacy ? "Open text copy" : "Edit copy", native_edit, d);
            W *archive=btn(b,NULL,"Edit + keep original",native_edit,d);
            g_object_set_data(G_OBJECT(archive),"archive",d);
            gtk_widget_set_tooltip_text(archive,"Embed the entire source, including hidden data, in the PRISM copy. 32 MiB combined limit.");
            gtk_widget_set_tooltip_text(edit, odf ? "Text, notes and supported cells only. Styles and original positions are not retained." : legacy ? "Bounded legacy PPT text view. Original layouts, media and animations are not imported. Keep the original."
                : "Import text, inline pictures, slides, notes or typed cells. Charts and complex styles may be omitted. Keep the original.");
        }
        W *notice = d->engine_error = cl(pad(box(1, 8), 12), "glass");
        gtk_box_insert_child_after(BOX(d->root), notice, d->bar);
        W *hint = label("Office preview unavailable. Your original file is unchanged.");
        gtk_label_set_ellipsize(GTK_LABEL(hint), PANGO_ELLIPSIZE_NONE);
        gtk_label_set_wrap(GTK_LABEL(hint), TRUE);
        APP(notice, hint);
        if (g_str_has_suffix(lower, ".pptx")) {
            W *native = btn(notice, NULL, "Read with native Slides", slide_preview_open, d);
            gtk_widget_set_tooltip_text(native, "Offline preview of text, pictures and simple tables. Links are inactive.");
        }
        btn(notice, NULL, "Retry Office preview", office_retry, d);
        gtk_widget_hide(notice);
        office_retry(NULL, d);
    } else if (pdf) {
        d->pdf = g_strdup(d->path);
        if (pref("history", 1)) {
            S(k) = reading_key(d, "reading");
            d->number = MAX(1, pref(k, 1));
        }
        render(d);
    } else {
        S(out) = scratch("png");
        job(d->s, d, "png", out, (char *[]){d->path, "3200", NULL}, show_pic);
    }
}
#include "space_exchange.h"
static const char *detect(const char *p, guchar *h, int n) {
    gboolean uncertain;
    S(m) = g_content_type_guess(p, h, n, &uncertain);
    S(low) = g_ascii_strdown(p, -1);
    if (g_str_has_suffix(low,".prismspace")) return "Space bundle";
    if (n >= 5 && !memcmp(h, "%PDF-", 5))
        return "PDF";
    if (g_regex_match_simple("\\.(docx?|pptx?|xlsx?|od[pts]|rtf)$", low, 0, 0))
        return "Office";
    if (g_str_has_prefix(m, "image/"))
        return "Image";
    if (g_str_has_prefix(m, "audio/") || g_str_has_prefix(m, "video/"))
        return "Media";
    if (g_regex_match_simple("\\.(zip|tar|gz|xz|bz2|7z|tgz)$", low, 0, 0) || EQ(m, "application/zip"))
        return "Archive";
    if (!memchr(h, 0, n) && (g_utf8_validate((char *)h, n, NULL) || g_str_has_prefix(m, "text/")))
        return "Text";
    return "Binary";
}
static void media_error(GtkMediaStream *m, GParamSpec *p, Doc *d) {
    const GError *e = gtk_media_stream_get_error(m);
    if (e)
        msg(d->s, e->message);
}
static void open_path(Shell *s, const char *path) {
    if (!path || !*path)
        return;
    if (g_str_has_prefix(path, "Project:") || g_str_has_suffix(path, ".prism")) {
        project_open(s, path, path);
        return;
    }
    if (g_str_has_prefix(path, "Note:"))
        for (int i = 0; i < gtk_notebook_get_n_pages(GTK_NOTEBOOK(s->tabs)); i++) {
            Doc *other =
                g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(s->tabs), i)), "doc");
            if (EQ(other->path, path)) {
                gtk_notebook_set_current_page(GTK_NOTEBOOK(s->tabs), i);
                page_view(s, "Tabs");
                return;
            }
        }
    if (g_str_has_prefix(path, "Space:")) {
        board_open(s, path);
        return;
    }
    if (g_str_has_prefix(path, "Note:")) {
        Doc *d = tab(s, path, "Note");
        S(t) = get(path, "");
        editor(d, t, TRUE);
        return;
    }
    S(p) = g_canonicalize_filename(path, NULL);
    if (g_file_test(p, G_FILE_TEST_IS_DIR)) {
        folder(s, p);
        page_view(s, "Files");
        return;
    }
    if (!g_file_test(p, G_FILE_TEST_IS_REGULAR)) {
        msg(s, "Unavailable file or unsupported special device");
        return;
    }
    FILE *f = fopen(p, "rb");
    if (!f) {
        msg(s, g_strerror(errno));
        return;
    }
    guchar h[4096];
    int n = fread(h, 1, sizeof h, f);
    fclose(f);
    const char *k = detect(p, h, n);
    Doc *d = tab(s, p, k);
    if (EQ(k,"Space bundle")) {
        APP(d->root, label("Import this Space and embedded resources into a new private workspace."));
        btn(d->root,NULL,"Import a copy",import_space,d);
    } else if (EQ(k, "Text"))
        read_editor(d, p);
    else if (EQ(k, "Media")) {
        W *v = gtk_video_new_for_filename(p);
        gtk_video_set_autoplay(GTK_VIDEO(v), FALSE);
        d->media = v;
        APP(d->root, grow(v));
        ON(gtk_video_get_media_stream(GTK_VIDEO(v)), "notify::error", media_error, d);
        cmd(d->bar, s, "view-fullscreen-symbolic", "Fullscreen", "Fullscreen");
        APP(d->bar, wide(label("Playback")));
        cmd(d->bar, s, "folder-download-symbolic", "Add to shelf", "Collect");
    } else if (EQ(k, "Archive")) {
        S(out) = scratch("txt");
        job(s, d, "list", out, (char *[]){p, NULL}, read_editor);
    } else if (EQ(k, "Binary")) {
        GString *a = g_string_new("Unsupported format   /   Hex preview\n");
        for (int i = 0; i < n; i++) {
            if (i % 16 == 0)
                g_string_append_printf(a, "\n%06x    ", i);
            g_string_append_printf(a, "%02x ", h[i]);
        }
        editor(d, a->str, FALSE);
        g_string_free(a, TRUE);
    } else
        picture(d);
}
