static void outline_jump(W *control, Studio *s) {
    int line = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(control), "line"));
    s->index = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(control), "page"));
    gtk_window_destroy(GTK_WINDOW(gtk_widget_get_root(control)));
    studio_load(s);
    GtkTextView *view = GTK_TEXT_VIEW(s->body);
    GtkTextBuffer *buffer = gtk_text_view_get_buffer(view);
    GtkTextIter iter;
    gtk_text_buffer_get_iter_at_line(buffer, &iter, line);
    gtk_text_buffer_place_cursor(buffer, &iter);
    gtk_widget_grab_focus(s->body);
    gtk_text_view_scroll_to_iter(view, &iter, .1, TRUE, 0, .15);
}
static void show_outline(W *w, Studio *s) {
    W *body = dialog(s->d->s, "Document outline", 440, 500);
    W *list = box(1, 4);
    APP(body, grow(scroll(list)));
    int count = 0;
    for (size_t i = 0; i < len(s->pages); i++) {
        g_auto(GStrv) rows = g_strsplit(str(at(s->pages, i), "body"), "\n", -1);
        for (int line = 0; rows[line]; line++) {
            const char *row = rows[line];
            int level = g_str_has_prefix(row, "# ") ? 1 : g_str_has_prefix(row, "## ") ? 2 : 0;
            if (!level)
                continue;
            if (++count > 500) {
                APP(list, label("Showing the first 500 headings"));
                return;
            }
            S(text) = F("%02zu    %s%s", i + 1, level == 2 ? "        " : "", row + level + 1);
            W *control = btn(list, NULL, text, outline_jump, s);
            W *child = gtk_button_get_child(GTK_BUTTON(control));
            if (GTK_IS_LABEL(child)) {
                gtk_label_set_xalign(GTK_LABEL(child), 0);
                gtk_label_set_ellipsize(GTK_LABEL(child), PANGO_ELLIPSIZE_END);
            }
            g_object_set_data(G_OBJECT(control), "page", GINT_TO_POINTER((int)i));
            g_object_set_data(G_OBJECT(control), "line", GINT_TO_POINTER(line));
        }
    }
    if (!count)
        APP(list, label("Use H1 or H2 to add headings to the outline."));
}
static void insert_table(W *control, Studio *s) {
    GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(s->body));
    GtkTextIter iter;
    gtk_text_buffer_get_iter_at_mark(buffer, &iter, gtk_text_buffer_get_insert(buffer));
    S(text) = F("%s|Item|Quantity|Notes|\n| | | |\n| | | |%s", gtk_text_iter_starts_line(&iter) ? "" : "\n",
                gtk_text_iter_ends_line(&iter) ? "" : "\n");
    gtk_text_buffer_insert_at_cursor(buffer, text, -1);
    gtk_widget_grab_focus(s->body);
}
