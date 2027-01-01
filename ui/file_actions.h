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
static guint64 folder_total_size(const char *root, guint *items_out, guint depth, GCancellable *cancel, gboolean *partial) {
    if (depth > 32 || *items_out >= 100000) { *partial = TRUE; return 0; }
    GDir *dir = g_dir_open(root, 0, NULL);
    if (!dir) { *partial = TRUE; return 0; }
    guint64 total = 0;
    const char *name;
    while ((name = g_dir_read_name(dir)) != NULL) {
        if (*items_out>=100000 || g_cancellable_is_cancelled(cancel)) { *partial=TRUE; break; }
        S(child) = g_build_filename(root, name, NULL);
        GStatBuf st;
        if (g_lstat(child, &st)) { *partial=TRUE; continue; }
        (*items_out)++;
        if (S_ISLNK(st.st_mode)) continue;
        if (S_ISDIR(st.st_mode)) total += folder_total_size(child, items_out, depth + 1,cancel,partial);
        else if (S_ISREG(st.st_mode)) total += st.st_size;
    }
    g_dir_close(dir);
    return total;
}
static char *file_sha256(const char *path, const GStatBuf *before, GCancellable *cancel) {
    int fd = g_open(path,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC,0);
    if (fd < 0) return g_strdup("Unreadable");
    GStatBuf st;
    gboolean ok = !fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_dev==before->st_dev &&
        st.st_ino==before->st_ino && st.st_size==before->st_size;
    g_autoptr(GChecksum) sum = g_checksum_new(G_CHECKSUM_SHA256);
    guchar buf[65536];
    gint64 left = before->st_size;
    while (ok && left>0 && !g_cancellable_is_cancelled(cancel)) {
        ssize_t n = read(fd,buf,MIN((gint64)sizeof(buf),left));
        if (n<=0) break;
        g_checksum_update(sum,buf,n);
        left -= n;
    }
    ok = ok && !left && !fstat(fd,&st) && st.st_ctim.tv_sec==before->st_ctim.tv_sec &&
         st.st_ctim.tv_nsec==before->st_ctim.tv_nsec;
    close(fd);
    return g_strdup(ok ? g_checksum_get_string(sum) : "Changed or incomplete read");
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
typedef struct {
    GWeakRef result;
    GPtrArray *files;
} PropertyRequest;

static void properties_free(gpointer data) {
    PropertyRequest *request = data;
    g_weak_ref_clear(&request->result);
    g_ptr_array_unref(request->files);
    g_free(request);
}
static void properties_run(GTask *task, gpointer source, gpointer data, GCancellable *cancel) {
    PropertyRequest *request = data;
    g_autoptr(GString) report = g_string_new(NULL);
    for (guint i=0;i<MIN(request->files->len,8u);i++) {
        if (g_task_return_error_if_cancelled(task)) return;
        const char *path = request->files->pdata[i];
        S(name) = g_filename_display_name(path);
        g_string_append_printf(report,"%s%s\n",i ? "\n\n" : "",name);
        GStatBuf st;
        if (g_lstat(path,&st)) {
            g_string_append(report,"Unavailable");
            continue;
        }
        g_autoptr(GDateTime) date = g_date_time_new_from_unix_local(st.st_mtime);
        S(when) = date ? g_date_time_format(date,"%d %b %Y %H:%M") : g_strdup("");
        guint64 bytes = st.st_size;
        if (S_ISDIR(st.st_mode)) {
            guint items = 0;
            gboolean partial = FALSE;
            bytes = folder_total_size(path,&items,0,cancel,&partial);
            g_string_append_printf(report,"Folder · %u items%s · ",items,partial ? " (partial)" : "");
        } else if (S_ISLNK(st.st_mode)) g_string_append(report,"Symbolic link · ");
        S(size) = g_format_size(bytes);
        g_string_append_printf(report,"%s  •  %03o  •  %s",size,st.st_mode & 0777,when);
        if (S_ISREG(st.st_mode) && request->files->len==1) {
            S(hash) = file_sha256(path,&st,cancel);
            g_string_append_printf(report,"\nSHA-256  %s",hash);
        }
    }
    if (request->files->len>8) g_string_append(report,"\n\nShowing the first eight items");
    g_task_return_pointer(task,g_string_free(g_steal_pointer(&report),FALSE),g_free);
}
static void properties_done(GObject *source,GAsyncResult *result,gpointer data) {
    PropertyRequest *request = g_task_get_task_data(G_TASK(result));
    g_autoptr(GObject) view = g_weak_ref_get(&request->result);
    S(report) = g_task_propagate_pointer(G_TASK(result),NULL);
    if (view && report) gtk_label_set_text(GTK_LABEL(view),report);
}
static void file_properties(W *w, Shell *s) {
    g_autoptr(GPtrArray) files = file_snapshot(s);
    if (!files->len) return;
    W *b = dialog(s,"File properties",480,320);
    S(summary) = F("%u selected",files->len);
    APP(b,cl(label(summary),"section"));
    W *report = label("Reading properties…");
    gtk_label_set_ellipsize(GTK_LABEL(report),PANGO_ELLIPSIZE_NONE);
    gtk_label_set_wrap(GTK_LABEL(report),TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(report),PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(report),48);
    gtk_label_set_selectable(GTK_LABEL(report),TRUE);
    gtk_widget_set_valign(report,GTK_ALIGN_START);
    APP(b,grow(scroll(report)));
    PropertyRequest *request = g_new0(PropertyRequest,1);
    request->files = g_steal_pointer(&files);
    g_weak_ref_init(&request->result,G_OBJECT(report));
    g_autoptr(GCancellable) cancel = g_cancellable_new();
    g_signal_connect_object(b,"unmap",G_CALLBACK(g_cancellable_cancel),cancel,G_CONNECT_SWAPPED);
    g_autoptr(GTask) task = g_task_new(NULL,cancel,properties_done,NULL);
    g_task_set_task_data(task,request,properties_free);
    g_task_run_in_thread(task,properties_run);
}
