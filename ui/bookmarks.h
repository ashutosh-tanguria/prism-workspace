// Versioned with the same file identity as reading position. Preserve the
// legacy single mark until the first successful collection write.
static J *bookmark_list(Doc *d) {
    S(key) = reading_key(d, "bookmarks");
    S(data) = get(key, NULL);
    J *items = data ? json_tokener_parse(data) : NULL;
    if (items && json_object_is_type(items, json_type_array)) return items;
    if (items) json_object_put(items);
    items = json_object_new_array();
    S(old) = reading_key(d, "bookmark");
    int page = pref(old, 0);
    if (page > 0 && page <= d->count) push(items, json_object_new_int(page));
    return items;
}
static void bookmark_toggle(Doc *d, int page) {
    if (!d || !d->pdf || page < 1 || page > d->count) return;
    J *items = bookmark_list(d);
    size_t pos = 0;
    while (pos < len(items) && json_object_get_int(at(items, pos)) < page) pos++;
    gboolean remove = pos < len(items) && json_object_get_int(at(items,pos)) == page;
    if (remove) json_object_array_del_idx(items, pos, 1);
    else {
        for (size_t j = len(items); j > pos; j--)
            json_object_array_put_idx(items, j, json_object_get(at(items,j-1)));
        json_object_array_put_idx(items, pos, json_object_new_int(page));
    }
    S(key) = reading_key(d, "bookmarks");
    S(status) = F(remove ? "Removed bookmark · %d" : "Bookmarked page %d", page);
    msg(d->s, put(key, encode(items)) ? status : "Could not save bookmarks");
    json_object_put(items);
}
static void bookmark_show(W *, Shell *);
static void bookmark_action(W *w, Shell *s) {
    Doc *d = current(s);
    if (!d || !d->pdf) return;
    int n = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "page"));
    W *pop = gtk_widget_get_ancestor(w, GTK_TYPE_POPOVER);
    if (n <= 0) {
        bookmark_toggle(d, n ? -n : d->number);
        bookmark_show(pop, s);
        return;
    }
    gtk_popover_popdown(GTK_POPOVER(pop));
    Flow *f = d->flow;
    if (f && f->columns) flow_jump(f, n);
    else { d->number = n; render(d); }
}
static void bookmark_show(W *pop, Shell *s) {
    Doc *d = current(s);
    if (!d || !d->pdf) return;
    W *body = pad(box(1, 4), 8), *list = box(1, 2);
    J *items = bookmark_list(d);
    gboolean marked = FALSE;
    for (size_t j = 0; j < len(items); j++) {
        int page = json_object_get_int(at(items,j));
        if (page < 1 || page > d->count) continue;
        marked |= page == d->number;
        W *row = box(0, 4);
        APP(list, row);
        S(text) = F("Page %d", page);
        W *go = wide(btn(row, NULL, text, bookmark_action, s));
        W *del = btn(row, "edit-delete-symbolic", "Remove bookmark", bookmark_action, s);
        g_object_set_data(G_OBJECT(go), "page", GINT_TO_POINTER(page));
        g_object_set_data(G_OBJECT(del), "page", GINT_TO_POINTER(-page));
    }
    json_object_put(items);
    S(title) = F(marked ? "Unmark page %d   Ctrl+D" : "Mark page %d   Ctrl+D", d->number);
    btn(body, NULL, title, bookmark_action, s);
    if (CHILD(list)) {
        W *pane = scroll(list);
        gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(pane), TRUE);
        gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(pane), 310);
        APP(body, pane);
    } else {
        APP(body, list);
        APP(list, pad(label("No saved pages"), 8));
    }
    gtk_popover_set_child(GTK_POPOVER(pop), body);
}
static void bookmark_menu(W *bar, Shell *s) {
    W *m = gtk_menu_button_new(), *pop = gtk_popover_new();
    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(m), "user-bookmarks-symbolic");
    gtk_widget_set_tooltip_text(m, "Bookmarks · Ctrl+D");
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(m), pop);
    ON(pop, "show", bookmark_show, s);
    APP(bar, m);
}
