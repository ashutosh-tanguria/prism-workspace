#include "trash_restore.h"
static W *active_file_view(Shell *s) {
    if (s->filegrid && s->fileview &&
        EQ(gtk_stack_get_visible_child_name(GTK_STACK(s->fileview)), "grid"))
        return s->filegrid;
    return s->files;
}
static void file_scroll_to(Shell *s, guint index) {
    if (active_file_view(s) == s->filegrid)
        gtk_grid_view_scroll_to(GTK_GRID_VIEW(s->filegrid), index, GTK_LIST_SCROLL_FOCUS, NULL);
    else
        gtk_list_view_scroll_to(GTK_LIST_VIEW(s->files), index, GTK_LIST_SCROLL_FOCUS, NULL);
}
// Take a snapshot before leaving a folder. The directory model can reorder while a job runs.
static guint first_file(Shell *s) {
    g_autoptr(GtkBitset) set = gtk_selection_model_get_selection(s->selection);
    return gtk_bitset_get_minimum(set);
}
static char *file_path_at(Shell *s, guint index, gboolean regular) {
    if (index == GTK_INVALID_LIST_POSITION)
        return NULL;
    g_autoptr(GFileInfo) i = g_list_model_get_item(G_LIST_MODEL(s->selection), index);
    if (!i || (regular && g_file_info_get_file_type(i) != G_FILE_TYPE_REGULAR))
        return NULL;
    return g_build_filename(s->folder, g_file_info_get_name(i), NULL);
}
static char *selected(Shell *s) {
    S(path) = file_path_at(s, first_file(s), FALSE);
    g_object_set_data_full(G_OBJECT(s->files), "first-path", g_steal_pointer(&path), g_free);
    return g_object_get_data(G_OBJECT(s->files), "first-path");
}
static GPtrArray *file_snapshot(Shell *s) {
    GPtrArray *paths = g_ptr_array_new_with_free_func(g_free);
    g_autoptr(GtkBitset) set = gtk_selection_model_get_selection(s->selection);
    GtkBitsetIter it;
    guint k;
    for (gboolean valid = gtk_bitset_iter_init_first(&it, set, &k); valid;
         valid = gtk_bitset_iter_next(&it, &k)) {
        char *path = file_path_at(s, k, FALSE);
        if (path)
            g_ptr_array_add(paths, path);
    }
    return paths;
}
static void stage_files(Shell *s, gboolean cut) {
    g_autoptr(GPtrArray) files = file_snapshot(s);
    if (!files->len)
        return;
    S(t) = F("%u selected to %s • Paste in the destination folder", files->len, cut ? "move" : "copy");
    msg(s, t);
    s->cut = cut;
    g_object_set_data_full(G_OBJECT(s->files), "clipboard", g_steal_pointer(&files),
                           (GDestroyNotify)g_ptr_array_unref);
}
typedef struct {
    GPtrArray *paths;
    char *destination, *first_error;
    gboolean cut;
    guint success;
    GWeakRef owner;
} FileBatch;
static void batch_free(gpointer data) {
    FileBatch *b = data;
    g_ptr_array_unref(b->paths);
    g_free(b->destination);
    g_free(b->first_error);
    g_weak_ref_clear(&b->owner);
    g_free(b);
}
// Copy into a private directory on the destination volume first. Interrupted copies
// never occupy the requested name. Disallow cross-device move fallback.
static gboolean file_operation(const char *path, const char *dest, gboolean cut, GError **error) {
    g_autoptr(GFile) src = g_file_new_for_path(path);
    if (!dest)
        return g_file_trash(src, NULL, error);
    S(name) = g_path_get_basename(path);
    S(target) = g_build_filename(dest, name, NULL);
    g_autoptr(GFile) dst = g_file_new_for_path(target);
    if (g_file_equal(src, dst)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_EXISTS, "Source and destination are identical");
        return FALSE;
    }
    if (cut)
        return g_file_move(src, dst, G_FILE_COPY_NOFOLLOW_SYMLINKS | G_FILE_COPY_NO_FALLBACK_FOR_MOVE,
                           NULL, NULL, NULL, error);
    if (g_file_query_file_type(src, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL) != G_FILE_TYPE_REGULAR) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "Copy supports regular files only");
        return FALSE;
    }
    S(tmp) = g_build_filename(dest, ".prism-copy-XXXXXX", NULL);
    if (!g_mkdtemp(tmp)) {
        g_set_error_literal(error, G_IO_ERROR, g_io_error_from_errno(errno), g_strerror(errno));
        return FALSE;
    }
    S(stage) = g_build_filename(tmp, "part", NULL);
    g_autoptr(GFile) part = g_file_new_for_path(stage);
    gboolean ok = g_file_copy(src, part, G_FILE_COPY_NOFOLLOW_SYMLINKS, NULL, NULL, NULL, error);
    if (ok && link(stage, target) != 0) {
        g_set_error_literal(error, G_IO_ERROR, g_io_error_from_errno(errno), g_strerror(errno));
        ok = FALSE;
    }
    g_unlink(stage);
    g_rmdir(tmp);
    return ok;
}
#include "folder_copy.h"
static void batch_run(GTask *task, gpointer source, gpointer data, GCancellable *cancelled) {
    FileBatch *b = data;
    for (guint i = 0; i < b->paths->len; i++) {
        g_autoptr(GError) error = NULL;
        const char *path = b->paths->pdata[i];
        gboolean folder=b->destination && !b->cut && g_file_test(path,G_FILE_TEST_IS_DIR);
        if (folder ? copy_folder(path,b->destination,&error) : file_operation(path, b->destination, b->cut, &error))
            b->success++;
        else if (!b->first_error) {
            S(name) = g_filename_display_basename(path);
            b->first_error = F("%s • %s", name, error->message);
        }
    }
    g_task_return_boolean(task, TRUE);
}
static void batch_done(GObject *source, GAsyncResult *result, gpointer data) {
    FileBatch *b = g_task_get_task_data(G_TASK(result));
    g_autoptr(GObject) owner = g_weak_ref_get(&b->owner);
    if (owner && gtk_widget_get_root(GTK_WIDGET(owner))) {
        Shell *s = data;
        g_object_set_data(owner, "batch", NULL);
        if (b->cut && b->destination && g_object_get_data(owner, "clipboard") == b->paths)
            g_object_set_data(owner, "clipboard", NULL);
        S(t) = F("%u of %u %s%s%s", b->success, b->paths->len,
                 !b->destination ? "trashed" : b->cut ? "moved" : "copied",
                 b->first_error ? " • " : "", b->first_error ?: "");
        msg(s, t);
    }
    g_application_release(G_APPLICATION(app));
}
static void start_batch(Shell *s, GPtrArray *paths, const char *dest, gboolean cut) {
    if (!paths || !paths->len)
        return;
    if (g_object_get_data(G_OBJECT(s->files), "batch")) {
        msg(s, "Another file operation is running");
        return;
    }
    FileBatch *b = g_new0(FileBatch, 1);
    g_weak_ref_init(&b->owner, G_OBJECT(s->files));
    b->paths = g_ptr_array_ref(paths);
    b->destination = g_strdup(dest);
    b->cut = cut;
    g_object_set_data(G_OBJECT(s->files), "batch", b);
    msg(s, "Working on selected files…");
    g_application_hold(G_APPLICATION(app));
    g_autoptr(GTask) task = g_task_new(NULL, NULL, batch_done, s);
    g_task_set_task_data(task, b, batch_free);
    g_task_run_in_thread(task, batch_run);
}
static void trash_confirmed(W *w, Shell *s) {
    start_batch(s, g_object_get_data(G_OBJECT(w), "paths"), NULL, FALSE);
    dismiss(w);
}
static void confirm_trash(Shell *s) {
    g_autoptr(GPtrArray) files = file_snapshot(s);
    if (!files->len)
        return;
    S(title) = F("Move %u item%s to Trash?", files->len, files->len == 1 ? "" : "s");
    W *b = dialog(s, title, 390, 120);
    for (guint i = 0; i < MIN(files->len, 5u); i++) {
        S(n) = g_filename_display_basename(files->pdata[i]);
        APP(b, label(n));
    }
    if (files->len > 5) {
        S(extra) = F("… and %u more", files->len - 5);
        APP(b, label(extra));
    }
    W *w = cl(btn(b, NULL, "Move to Trash", trash_confirmed, s), "destructive-action");
    g_object_set_data_full(G_OBJECT(w), "paths", g_steal_pointer(&files), (GDestroyNotify)g_ptr_array_unref);
}
static guint64 folder_total_size(const char *root, guint *items_out, guint depth) {
    if (depth > 8 || *items_out > 20000) return 0;
    GDir *dir = g_dir_open(root, 0, NULL);
    if (!dir) return 0;
    guint64 total = 0;
    const char *name;
    while ((name = g_dir_read_name(dir)) != NULL && *items_out <= 20000) {
        S(child) = g_build_filename(root, name, NULL);
        GStatBuf st;
        if (g_lstat(child, &st)) continue;
        (*items_out)++;
        if (S_ISLNK(st.st_mode)) continue;
        if (S_ISDIR(st.st_mode)) total += folder_total_size(child, items_out, depth + 1);
        else if (S_ISREG(st.st_mode)) total += st.st_size;
    }
    g_dir_close(dir);
    return total;
}
static char *file_sha256(const char *path, gint64 size) {
    if (size < 0 || size > (64 << 20)) return g_strdup("Skipped (> 64 MiB)");
    FILE *fp = g_fopen(path, "rb");
    if (!fp) return g_strdup("Unreadable");
    GChecksum *sum = g_checksum_new(G_CHECKSUM_SHA256);
    guchar buf[32768];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, fp)) > 0)
        g_checksum_update(sum, buf, n);
    fclose(fp);
    char *hex = g_strdup(g_checksum_get_string(sum));
    g_checksum_free(sum);
    return hex;
}
static void batch_rename_apply(W *w, Shell *s) {
    W *b = gtk_widget_get_parent(w);
    GPtrArray *files = g_object_get_data(G_OBJECT(b), "paths");
    const char *prefix = TXT(g_object_get_data(G_OBJECT(b), "prefix"));
    const char *suffix = TXT(g_object_get_data(G_OBJECT(b), "suffix"));
    const char *find = TXT(g_object_get_data(G_OBJECT(b), "find"));
    const char *rep = TXT(g_object_get_data(G_OBJECT(b), "replace"));
    gboolean number = gtk_check_button_get_active(GTK_CHECK_BUTTON(g_object_get_data(G_OBJECT(b), "number")));
    if (!files || !files->len) { dismiss(b); return; }
    guint done = 0;
    for (guint i = 0; i < files->len; i++) {
        const char *path = files->pdata[i];
        S(dir) = g_path_get_dirname(path);
        S(base) = g_path_get_basename(path);
        const char *dot = strrchr(base, '.');
        gboolean has_ext = dot && dot != base;
        S(stem) = has_ext ? g_strndup(base, dot - base) : g_strdup(base);
        const char *ext = has_ext ? dot : "";
        if (*find) {
            g_autoptr(GString) gs = g_string_new(stem);
            g_string_replace(gs, find, rep, 0);
            g_free(stem);
            stem = g_strdup(gs->str);
        }
        S(next_name) = number
            ? F("%s%s%s_%03u%s", prefix, stem, suffix, i + 1, ext)
            : F("%s%s%s%s", prefix, stem, suffix, ext);
        if (strchr(next_name, '/') || !*next_name || EQ(next_name, ".") || EQ(next_name, "..") || EQ(next_name, base))
            continue;
        S(target) = g_build_filename(dir, next_name, NULL);
        if (g_file_test(target, G_FILE_TEST_EXISTS)) continue;
        g_autoptr(GFile) src = g_file_new_for_path(path);
        g_autoptr(GFile) dst = g_file_new_for_path(target);
        if (g_file_move(src, dst, G_FILE_COPY_NOFOLLOW_SYMLINKS | G_FILE_COPY_NO_FALLBACK_FOR_MOVE,
                        NULL, NULL, NULL, NULL))
            done++;
    }
    S(note) = F("Renamed %u of %u items", done, files->len);
    msg(s, note);
    dismiss(b);
}
static void batch_rename_dialog(W *w, Shell *s) {
    (void)w;
    g_autoptr(GPtrArray) files = file_snapshot(s);
    if (!files->len) { msg(s, "Select files to rename"); return; }
    S(title) = F("Batch rename %u item%s", files->len, files->len == 1 ? "" : "s");
    W *b = dialog(s, title, 420, 260);
    W *prefix = entry("Prefix (optional)");
    W *suffix = entry("Suffix before extension (optional)");
    W *find = entry("Find text in filename");
    W *rep = entry("Replace with");
    W *number = gtk_check_button_new_with_label("Append sequence number (_001, _002, …)");
    APP(b, prefix); APP(b, suffix); APP(b, find); APP(b, rep); APP(b, number);
    g_object_set_data_full(G_OBJECT(b), "paths", g_steal_pointer(&files), (GDestroyNotify)g_ptr_array_unref);
    g_object_set_data(G_OBJECT(b), "prefix", prefix);
    g_object_set_data(G_OBJECT(b), "suffix", suffix);
    g_object_set_data(G_OBJECT(b), "find", find);
    g_object_set_data(G_OBJECT(b), "replace", rep);
    g_object_set_data(G_OBJECT(b), "number", number);
    cl(btn(b, NULL, "Rename items", batch_rename_apply, s), "suggested-action");
}
static void file_properties(W *w, Shell *s) {
    g_autoptr(GPtrArray) files = file_snapshot(s);
    if (!files->len)
        return;
    W *b = dialog(s, "File properties", 480, 320);
    S(summary) = F("%u selected", files->len);
    APP(b, cl(label(summary), "section"));
    for (guint i = 0; i < MIN(files->len, 8u); i++) {
        const char *path = files->pdata[i];
        GStatBuf st;
        if (g_lstat(path, &st))
            continue;
        S(name) = g_filename_display_name(path);
        W *text = label(name);
        gtk_label_set_selectable(GTK_LABEL(text), TRUE);
        gtk_widget_set_tooltip_text(text, name);
        APP(b, text);
        g_autoptr(GDateTime) date = g_date_time_new_from_unix_local(st.st_mtime);
        S(when) = date ? g_date_time_format(date, "%d %b %Y %H:%M") : g_strdup("");
        if (S_ISDIR(st.st_mode)) {
            guint items = 0;
            guint64 bytes = folder_total_size(path, &items, 0);
            S(size) = g_format_size(bytes);
            S(line) = F("Folder · %u items · %s  •  %03o  •  %s", items, size, st.st_mode & 0777, when);
            APP(b, cl(label(line), "mini"));
        } else {
            S(size) = g_format_size(st.st_size);
            S(line) = F("%s  •  %03o  •  %s", size, st.st_mode & 0777, when);
            APP(b, cl(label(line), "mini"));
            if (S_ISREG(st.st_mode) && files->len == 1) {
                S(sha) = file_sha256(path, st.st_size);
                S(sline) = F("SHA-256: %s", sha);
                W *sl = cl(label(sline), "mini");
                gtk_label_set_selectable(GTK_LABEL(sl), TRUE);
                APP(b, sl);
            }
        }
    }
    if (files->len > 8)
        APP(b, label("Showing the first eight items"));
}
