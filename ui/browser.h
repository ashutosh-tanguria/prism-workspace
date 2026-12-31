#include "file_actions.h"
#include "quick_look.h"
static void engine_diagnostics_ready(Doc *d, const char *path) {
    (void)d;
    S(raw) = NULL;
    if (!g_file_get_contents(path, &raw, NULL, NULL)) return;
    g_unlink(path);
    Shell *s = g_object_get_data(G_OBJECT(app), "diag-shell");
    if (!s) return;
    W *b = dialog(s, "Engine health & diagnostics", 480, 320);
    W *view = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), GTK_WRAP_WORD_CHAR);
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(view)), raw, -1);
    APP(b, grow(scroll(view)));
}
static void show_engine_diagnostics(W *w, Shell *s) {
    (void)w;
    g_object_set_data(G_OBJECT(app), "diag-shell", s);
    S(out) = scratch("txt");
    job(s, NULL, "engine-diagnostics", out, (char *[]){"/dev/null", NULL}, engine_diagnostics_ready);
}
static void activate_file(W *b, guint index, Shell *s) {
    (void)b;
    gtk_selection_model_select_item(s->selection, index, TRUE);
    S(p) = g_strdup(selected(s));
    open_path(s, p);
}
static gboolean filter_row(void *item, void *x) {
    Shell *s = x;
    GFileInfo *i = item;
    return (s->hidden || !g_file_info_get_is_hidden(i)) &&
           (!*TXT(s->filter) ||
            g_str_match_string(TXT(s->filter), g_file_info_get_display_name(i), TRUE));
}
static void filter_change(W *w, Shell *s) {
    gtk_filter_changed(s->filefilter, GTK_FILTER_CHANGE_DIFFERENT);
}
static void row_meta(GFileInfo *i, W *row) {
    W *name = NEXT(CHILD(row));
    W *size = NEXT(name);
    W *modified = NEXT(size);
    if (g_file_info_get_file_type(i) == G_FILE_TYPE_DIRECTORY)
        gtk_label_set_text(GTK_LABEL(size), "Folder");
    else {
        S(t) = g_format_size(g_file_info_get_size(i));
        gtk_label_set_text(GTK_LABEL(size), t);
    }
    g_autoptr(GDateTime) dt = g_file_info_get_modification_date_time(i);
    S(t) = dt ? g_date_time_format(dt, "%d %b  %H:%M") : g_strdup("");
    gtk_label_set_text(GTK_LABEL(modified), t);
}
static GdkContentProvider *row_drag(GtkDragSource *source, double x, double y, GtkListItem *r) {
    GFileInfo *i = gtk_list_item_get_item(r);
    if (!i)
        return NULL;
    GFile *f = G_FILE(g_file_info_get_attribute_object(i, "standard::file"));
    if (!f)
        return NULL;
    GValue v = G_VALUE_INIT;
    g_value_init(&v, GDK_TYPE_FILE_LIST);
    g_value_take_boxed(&v, gdk_file_list_new_from_array(&f, 1));
    GdkContentProvider *p = gdk_content_provider_new_for_value(&v);
    g_value_unset(&v);
    return p;
}
static void row_setup(GtkSignalListItemFactory *f, GtkListItem *r, Shell *s) {
    W *b = pad(box(0, 9), 5);
    APP(b, gtk_image_new());
    APP(b, wide(label("")));
    W *size = cl(label(""), "muted"), *date = cl(label(""), "mini");
    gtk_widget_set_size_request(size, 78, -1);
    gtk_widget_set_size_request(date, 95, -1);
    APP(b, size);
    APP(b, date);
    GtkDragSource *drag = gtk_drag_source_new();
    gtk_drag_source_set_actions(drag, GDK_ACTION_COPY);
    ON(drag, "prepare", row_drag, r);
    gtk_widget_add_controller(b, GTK_EVENT_CONTROLLER(drag));
    gtk_list_item_set_child(r, b);
}
static void row_bind(GtkSignalListItemFactory *f, GtkListItem *r, Shell *s) {
    GFileInfo *i = gtk_list_item_get_item(r);
    W *image = CHILD(gtk_list_item_get_child(r));
    GIcon *icon = g_file_info_get_symbolic_icon(i);
    if (icon)
        gtk_image_set_from_gicon(GTK_IMAGE(image), icon);
    else
        gtk_image_set_from_icon_name(GTK_IMAGE(image), "text-x-generic-symbolic");
    if (g_file_info_get_file_type(i) == G_FILE_TYPE_DIRECTORY)
        cl(image, "accent");
    else
        gtk_widget_remove_css_class(image, "accent");
    gtk_label_set_text(GTK_LABEL(NEXT(image)), g_file_info_get_display_name(i));
    row_meta(i, gtk_list_item_get_child(r));
}
static void grid_setup(GtkSignalListItemFactory *f, GtkListItem *r, Shell *s) {
    (void)f; (void)s;
    W *b = pad(box(1, 4), 8);
    gtk_widget_set_size_request(b, 104, 92);
    W *image = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(image), 42);
    APP(b, image);
    W *name = cl(label(""), "mini");
    gtk_label_set_ellipsize(GTK_LABEL(name), PANGO_ELLIPSIZE_MIDDLE);
    gtk_label_set_max_width_chars(GTK_LABEL(name), 14);
    gtk_label_set_justify(GTK_LABEL(name), GTK_JUSTIFY_CENTER);
    APP(b, name);
    gtk_list_item_set_child(r, b);
}
static void grid_bind(GtkSignalListItemFactory *f, GtkListItem *r, Shell *s) {
    (void)f; (void)s;
    GFileInfo *i = gtk_list_item_get_item(r);
    W *b = gtk_list_item_get_child(r);
    W *image = CHILD(b);
    GIcon *icon = g_file_info_get_symbolic_icon(i);
    if (icon)
        gtk_image_set_from_gicon(GTK_IMAGE(image), icon);
    else
        gtk_image_set_from_icon_name(GTK_IMAGE(image), "text-x-generic-symbolic");
    const char *name = g_file_info_get_display_name(i);
    gtk_label_set_text(GTK_LABEL(NEXT(image)), name);
    gtk_widget_set_tooltip_text(b, name);
}
static void toggle_file_layout(W *w, Shell *s) {
    (void)w;
    gboolean grid = !EQ(gtk_stack_get_visible_child_name(GTK_STACK(s->fileview)), "grid");
    gtk_stack_set_visible_child_name(GTK_STACK(s->fileview), grid ? "grid" : "list");
    num("filegrid", grid ? 1 : 0);
    gtk_widget_grab_focus(grid ? s->filegrid : s->files);
}
static void archive_ok(W *w, Shell *s) {
    W *b = gtk_widget_get_parent(w);
    const char *out = TXT(CHILD(b));
    if (!g_path_is_absolute(out) || !*out) {
        msg(s, "Use a full destination path");
        return;
    }
    if (EQ(g_object_get_data(G_OBJECT(b), "archive-mode"), "zip")) {
        g_autoptr(GPtrArray) files = file_snapshot(s);
        if (!files->len) return;
        char **argv = g_new0(char *, files->len + 1);
        for (guint i = 0; i < files->len; i++)
            argv[i] = files->pdata[i];
        job(s, NULL, "bundle", out, argv, NULL);
        g_free(argv);
        msg(s, "Building ZIP…   •   Ctrl+Escape to cancel");
    } else {
        const char *archive = selected(s);
        if (!archive) return;
        char *argv[] = {(char *)archive, NULL};
        job(s, NULL, "extract", out, argv, NULL);
        msg(s, "Extracting archive…   •   Ctrl+Escape to cancel");
    }
    dismiss(b);
}
static void archive_prompt(W *w, Shell *s, const char *mode) {
    (void)w;
    const char *file = selected(s);
    if (!file) { msg(s, "Select files first"); return; }
    gboolean zip = EQ(mode, "zip");
    W *b = dialog(s, zip ? "Compress selected to ZIP" : "Extract archive", 520, 125);
    g_object_set_data(G_OBJECT(b), "archive-mode", (gpointer)mode);
    W *e = entry("Full destination path");
    S(name) = g_path_get_basename(file);
    S(def) = zip ? F("%s/%s.zip", s->folder, name) : F("%s/%s", s->folder, name);
    gtk_editable_set_text(GTK_EDITABLE(e), def);
    APP(b, e);
    cl(btn(b, NULL, zip ? "Create ZIP" : "Extract here", archive_ok, s), "suggested-action");
}
static void archive_zip(W *w, Shell *s) { archive_prompt(w, s, "zip"); }
static void archive_extract(W *w, Shell *s) { archive_prompt(w, s, "extract"); }
static int compare_files(gconstpointer x, gconstpointer y, gpointer data) {
    GFileInfo *a = (void *)x, *b = (void *)y;
    int dir = (g_file_info_get_file_type(b) == G_FILE_TYPE_DIRECTORY) -
              (g_file_info_get_file_type(a) == G_FILE_TYPE_DIRECTORY);
    return dir ? dir
               : g_ascii_strcasecmp(g_file_info_get_display_name(a), g_file_info_get_display_name(b));
}
static void load_error(GtkDirectoryList *l, GParamSpec *p, Shell *s) {
    const GError *e = gtk_directory_list_get_error(l);
    if (e)
        msg(s, e->message);
}
static void browser_open_with(W *button, Shell *s) {
    S(path) = file_path_at(s,first_file(s),TRUE);
    if (!path) { msg(s,"Select a regular file first"); return; }
    g_autoptr(GFile) file = g_file_new_for_path(path);
    g_autoptr(GtkFileLauncher) chooser = gtk_file_launcher_new(file);
    gtk_file_launcher_set_always_ask(chooser,TRUE);
    gtk_file_launcher_launch(chooser,GTK_WINDOW(s->win),NULL,NULL,NULL);
}
static void make_browser(Shell *s) {
    s->dir = gtk_directory_list_new("standard::size,time::modified,standard::name,standard::display-"
                                    "name,standard::type,standard::is-hidden,standard::symbolic-icon",
                                    NULL);
    ON(s->dir, "notify::error", load_error, s);
    s->filefilter = GTK_FILTER(gtk_custom_filter_new(filter_row, s, NULL));
    GtkFilterListModel *filtered = gtk_filter_list_model_new(G_LIST_MODEL(s->dir), s->filefilter);
    GtkSortListModel *sorted = gtk_sort_list_model_new(
        G_LIST_MODEL(filtered), GTK_SORTER(gtk_custom_sorter_new(compare_files, NULL, NULL)));
    gtk_sort_list_model_set_incremental(sorted, TRUE);
    s->selection = GTK_SELECTION_MODEL(gtk_multi_selection_new(G_LIST_MODEL(sorted)));
    GtkListItemFactory *f = gtk_signal_list_item_factory_new();
    ON(f, "setup", row_setup, s);
    ON(f, "bind", row_bind, s);
    s->files = gtk_list_view_new(GTK_SELECTION_MODEL(s->selection), f);
    ON(s->files, "activate", activate_file, s);
    gtk_list_view_set_enable_rubberband(GTK_LIST_VIEW(s->files), TRUE);
    GtkListItemFactory *gf = gtk_signal_list_item_factory_new();
    ON(gf, "setup", grid_setup, s);
    ON(gf, "bind", grid_bind, s);
    s->filegrid = gtk_grid_view_new(GTK_SELECTION_MODEL(s->selection), gf);
    ON(s->filegrid, "activate", activate_file, s);
    gtk_grid_view_set_enable_rubberband(GTK_GRID_VIEW(s->filegrid), TRUE);
    gtk_grid_view_set_min_columns(GTK_GRID_VIEW(s->filegrid), 1);
    gtk_grid_view_set_max_columns(GTK_GRID_VIEW(s->filegrid), 8);
    s->fileview = gtk_stack_new();
    gtk_stack_add_named(GTK_STACK(s->fileview), s->files, "list");
    gtk_stack_add_named(GTK_STACK(s->fileview), s->filegrid, "grid");
    gtk_stack_set_visible_child_name(GTK_STACK(s->fileview), pref("filegrid", 0) ? "grid" : "list");
    W *actions = box(0, 4);
    APP(s->tools, actions);
    btn(actions, "view-reveal-symbolic", "Quick Look   Space", quick_start, s);
    btn(actions, "view-grid-symbolic", "Grid / list layout", toggle_file_layout, s);
    btn(actions, "package-x-generic-symbolic", "Compress to ZIP…", archive_zip, s);
    btn(actions, "folder-download-symbolic", "Extract archive…", archive_extract, s);
    cmd(actions, s, "edit-copy-symbolic", "Copy   Ctrl+C", "Copy");
    cmd(actions, s, "edit-cut-symbolic", "Cut   Ctrl+X", "Cut");
    cmd(actions, s, "edit-paste-symbolic", "Paste   Ctrl+V", "Paste");
    cmd(actions, s, "document-edit-symbolic", "Rename", "Rename");
    btn(actions, "view-list-symbolic", "Batch rename…", batch_rename_dialog, s);
    btn(actions, "dialog-information-symbolic", "Engine diagnostics", show_engine_diagnostics, s);
    btn(actions, "document-open-symbolic", "Open with…", browser_open_with, s);
    btn(actions, "document-properties-symbolic", "Properties", file_properties, s);
    cmd(actions, s, "user-trash-symbolic", "Move to Trash", "Trash selected");
    btn(actions,"edit-undo-symbolic","Restore from Trash",restore_trash,s);
    APP(actions, cl(wide(label("Space to preview  •  Ctrl or Shift to select")), "mini"));
}
static void folder(Shell *s, const char *path) {
    if (!path)
        return;
    S(p) = g_canonicalize_filename(path, NULL);
    if (!EQ(p, s->folder)) {
        g_free(s->previous);
        s->previous = s->folder;
        s->folder = g_strdup(p);
    }
    gtk_editable_set_text(GTK_EDITABLE(s->address), p);
    gtk_editable_set_position(GTK_EDITABLE(s->address), -1);
    g_autoptr(GFile) f = g_file_new_for_path(p);
    gtk_directory_list_set_file(s->dir, f);
    filter_change(NULL, s);
    location_update(s);
}
static void address(W *w, Shell *s) {
    folder(s, TXT(w));
    gtk_widget_hide(w);
}
static void inspect(Shell *s) {
    if (!s->info)
        return;
    clear(s->info);
    Doc *d = current(s);
    APP(s->info, cl(label("Inspector"), "section"));
    if (!d)
        return;
    S(n) = g_path_get_basename(d->path);
    APP(s->info, label(n));
    APP(s->info, cl(label(d->kind), "accent"));
    GStatBuf st;
    if (g_stat(d->path, &st))
        return;
    S(size) = g_format_size(st.st_size);
    S(mode) = F("Permissions   %03o", st.st_mode & 0777);
    S(m) = g_content_type_guess(d->path, NULL, 0, NULL);
    g_autoptr(GDateTime) date = g_date_time_new_from_unix_local(st.st_mtime);
    S(t) = g_date_time_format(date, "%d %b %Y  •  %H:%M");
    APP(s->info, label(size));
    APP(s->info, label(t));
    if (pref("power", 0)) {
        APP(s->info, label(mode));
        APP(s->info, label(m));
    }
    cmd(s->info, s, NULL, "Copy path", "Copy path");
    cmd(s->info, s, NULL, "Reveal in Files", "Reveal");
    cmd(s->info, s, NULL, "Add to shelf", "Collect");
    cmd(s->info, s, NULL, "Open externally", "External");
}
static void prompt_ok(W *w, Shell *s) {
    W *b = gtk_widget_get_parent(w);
    const char *a = g_object_get_data(G_OBJECT(b), "action");
    const char *v = TXT(CHILD(b));
    if (!*v)
        return;
    if (EQ(a, "Rename") || EQ(a, "New folder")) {
        if (strchr(v, '/') || EQ(v, ".") || EQ(v, ".."))
            return;
        S(p) = g_build_filename(s->folder, v, NULL);
        GError *e = NULL;
        g_autoptr(GFile) dst = g_file_new_for_path(p);
        if (EQ(a, "Rename")) {
            g_autoptr(GFile) src = g_file_new_for_path(g_object_get_data(G_OBJECT(b), "rename-path"));
            g_file_move(src, dst, G_FILE_COPY_NOFOLLOW_SYMLINKS, NULL, NULL, NULL, &e);
        } else
            g_file_make_directory(dst, NULL, &e);
        folder(s, s->folder);
        if (e) {
            msg(s, e->message);
            g_error_free(e);
        }
    } else if (EQ(a, "Save workspace")) {
        S(k) = F("workspace:%s", v);
        S(act) = F("Store:%s", k);
        action(s, act);
    } else if (EQ(a, "Open workspace")) {
        S(act) = F("Workspace:%s", v);
        action(s, act);
    } else {
        S(p) = F("%s:%s", EQ(a, "New space") ? "Space" : "Note", v);
        open_path(s, p);
    }
    dismiss(b);
}
static void prompt(Shell *s, const char *a) {
    if (EQ(a, "Rename")) {
        g_autoptr(GtkBitset) set = gtk_selection_model_get_selection(s->selection);
        if (gtk_bitset_get_size(set) != 1) {
            msg(s, "Select one item to rename");
            return;
        }
    }
    W *b = dialog(s, a, 370, 120);
    g_object_set_data_full(G_OBJECT(b), "action", g_strdup(a), g_free);
    W *e = entry("Name");
    APP(b, e);
    if (EQ(a, "Rename") && selected(s)) {
        g_object_set_data_full(G_OBJECT(b), "rename-path", g_strdup(selected(s)), g_free);
        S(n) = g_path_get_basename(selected(s));
        gtk_editable_set_text(GTK_EDITABLE(e), n);
    }
    cl(btn(b, NULL, a, prompt_ok, s), "suggested-action");
    ON(e, "activate", prompt_ok, s);
}
static void choose_done(GtkNativeDialog *n, int response, Shell *s) {
    if (response == GTK_RESPONSE_ACCEPT) {
        g_autoptr(GListModel) list = gtk_file_chooser_get_files(GTK_FILE_CHOOSER(n));
        for (guint i = 0; i < g_list_model_get_n_items(list); i++) {
            g_autoptr(GFile) file = g_list_model_get_item(list, i);
            S(p) = g_file_get_path(file);
            open_path(s, p);
        }
    }
    g_object_unref(n);
}
static void choose(Shell *s) {
    GtkFileChooserNative *n = gtk_file_chooser_native_new(
        "Open files", GTK_WINDOW(s->win), GTK_FILE_CHOOSER_ACTION_OPEN, "Open", "Cancel");
    gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(n), TRUE);
    ON(n, "response", choose_done, s);
    gtk_native_dialog_show(GTK_NATIVE_DIALOG(n));
}
