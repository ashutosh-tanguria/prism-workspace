static void panels(Shell *);
static gboolean previewable(const char *path) {
    GStatBuf st;
    return path && !g_str_has_suffix(path, ".prism") && !g_stat(path, &st) && S_ISREG(st.st_mode);
}
static gboolean quick_open(Shell *s, guint index) {
    S(path) = file_path_at(s, index, TRUE);
    if (!previewable(path))
        return FALSE;
    Doc *before = current(s);
    open_path(s, path);
    Doc *opened = current(s);
    if (!opened || before == opened)
        return FALSE;
    gtk_selection_model_select_item(s->selection, index, TRUE);
    gtk_list_view_scroll_to(GTK_LIST_VIEW(s->files), index, GTK_LIST_SCROLL_FOCUS, NULL);
    if (opened->view)
        gtk_text_view_set_editable(GTK_TEXT_VIEW(opened->view), FALSE);
    s->quick = opened;
    s->zen = TRUE;
    panels(s);
    return TRUE;
}
static void quick_start(W *w, Shell *s) {
    if (!quick_open(s, first_file(s)))
        msg(s, "Select a regular file for Quick Look • Enter opens projects and folders");
}
static guint adjacent_file(Shell *s, guint index, int direction) {
    guint count = g_list_model_get_n_items(G_LIST_MODEL(s->selection));
    if (index >= count)
        return GTK_INVALID_LIST_POSITION;
    for (gint64 next = (gint64)index + direction; next >= 0 && next < count; next += direction) {
        S(path) = file_path_at(s, next, TRUE);
        if (previewable(path))
            return next;
    }
    return GTK_INVALID_LIST_POSITION;
}
static gboolean quick_key(Shell *s, guint key, GdkModifierType modifiers) {
    Doc *d = s->quick;
    if (!d)
        return FALSE;
    gboolean ctrl = modifiers & GDK_CONTROL_MASK;
    gboolean quit = key == GDK_KEY_Escape || key == GDK_KEY_space || (ctrl && key == GDK_KEY_w);
    gboolean open = key == GDK_KEY_Return || key == GDK_KEY_KP_Enter;
    gboolean back = key == GDK_KEY_Left || key == GDK_KEY_Up;
    gboolean next = key == GDK_KEY_Right || key == GDK_KEY_Down;
    if (d != current(s) || d->dirty || d->pin ||
        !EQ(gtk_stack_get_visible_child_name(GTK_STACK(s->stack)), "Tabs")) {
        s->quick = NULL;
        s->zen = FALSE;
        panels(s);
        return FALSE;
    }
    if (!quit && !open && !back && !next)
        return ctrl && key != GDK_KEY_c;
    if (back || next) {
        guint pos = first_file(s);
        S(path) = file_path_at(s, pos, TRUE);
        if (!EQ(path, d->path))
            return TRUE;
        guint n = adjacent_file(s, pos, back ? -1 : 1);
        if (n != GTK_INVALID_LIST_POSITION && quick_open(s, n))
            close_doc(NULL, d);
        return TRUE;
    }
    s->quick = NULL;
    s->zen = FALSE;
    if (open) {
        if (d->view && d->draftkey)
            gtk_text_view_set_editable(GTK_TEXT_VIEW(d->view), TRUE);
    } else {
        close_doc(NULL, d);
        page_view(s, "Files");
        gtk_widget_grab_focus(s->files);
    }
    panels(s);
    return TRUE;
}
