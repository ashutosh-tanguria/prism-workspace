static void jump(W *w, Doc *d) {
    d->number = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "number"));
    render(d);
}
static void move_row(W *w, Doc *d) {
    W *r = gtk_widget_get_parent(w);
    W *prev = gtk_widget_get_prev_sibling(r);
    if (EQ(gtk_widget_get_tooltip_text(w), "Move up")) {
        if (prev)
            gtk_box_reorder_child_after(GTK_BOX(d->list), r, gtk_widget_get_prev_sibling(prev));
    } else if (NEXT(r))
        gtk_box_reorder_child_after(GTK_BOX(d->list), r, NEXT(r));
}
static void page_export(W *w, Doc *d) {
    GString *order = g_string_new(NULL);
    for (W *r = CHILD(d->list); r; r = NEXT(r))
        if (gtk_check_button_get_active(GTK_CHECK_BUTTON(CHILD(r))))
            g_string_append_printf(order, "%s%d", order->len ? "," : "",
                                   GPOINTER_TO_INT(g_object_get_data(G_OBJECT(r), "number")));
    if (order->len && *TXT(d->export))
        job(d->s, NULL, "pages", TXT(d->export), (char *[]){d->pdf, order->str, NULL}, NULL);
    else
        msg(d->s, "Select pages and enter a new PDF path");
    g_string_free(order, TRUE);
}
static void mini_ready(Doc *d, const char *p) {
    const char *k = strrchr(p, '/');
    if (k && d->list) {
        for (W *r = CHILD(d->list); r; r = NEXT(r))
            if (EQ(g_object_get_data(G_OBJECT(r), "key"), k)) {
                W *pic = CHILD(NEXT(CHILD(r)));
                gtk_picture_set_filename(GTK_PICTURE(pic), p);
                break;
            }
    }
    g_unlink(p);
}
static void pages_toggle(W *w, Doc *d) {
    if (!d->pdf)
        return;
    if (gtk_widget_get_visible(d->strip)) {
        gtk_widget_hide(d->strip);
        return;
    }
    if (!d->count) {
        S(count) = scratch("count");
        job(d->s, d, "count", count, (char *[]){d->pdf, NULL}, page_count);
        msg(d->s, "Counting pages • try again when ready");
        return;
    }
    clear(d->strip);
    gtk_widget_set_visible(d->strip, TRUE);
    int start = (d->number - 1) / 12 * 12 + 1, end = MIN(start + 11, d->count);
    S(t) = F("Pages %d – %d", start, end);
    APP(d->strip, cl(label(t), "section"));
    d->list = box(1, 5);
    W *sc = scroll(d->list);
    gtk_widget_set_size_request(sc, 202, -1);
    APP(d->strip, sc);
    for (int n = start; n <= end; n++) {
        W *r = box(0, 3);
        APP(d->list, r);
        S(text) = F("%d", n);
        W *check = gtk_check_button_new_with_label(text);
        gtk_check_button_set_active(GTK_CHECK_BUTTON(check), TRUE);
        APP(r, check);
        W *go = btn(r, NULL, "View", jump, d);
        W *pic = gtk_picture_new();
        gtk_widget_set_size_request(pic, 62, 72);
        gtk_button_set_child(GTK_BUTTON(go), pic);
        g_object_set_data(G_OBJECT(go), "number", GINT_TO_POINTER(n));
        g_object_set_data(G_OBJECT(r), "number", GINT_TO_POINTER(n));
        btn(r, "go-up-symbolic", "Move up", move_row, d);
        btn(r, "go-down-symbolic", "Move down", move_row, d);
        S(out) = scratch("png");
        g_object_set_data_full(G_OBJECT(r), "key", g_strdup(strrchr(out, '/')), g_free);
        job(d->s, d, "mini", out, (char *[]){d->pdf, text, NULL}, mini_ready);
    }
    d->export = entry("New PDF path");
    APP(d->strip, d->export);
    btn(d->strip, NULL, "Export checked pages", page_export, d);
}
static void page_count(Doc *d, const char *p) {
    S(n) = NULL;
    if (g_file_get_contents(p, &n, NULL, NULL)) {
        d->count = atoi(n);
        S(t) = F("%d / %d", d->number, d->count);
        gtk_label_set_text(GTK_LABEL(d->page), t);
        if (current(d->s) == d)
            gtk_label_set_text(GTK_LABEL(d->s->folio), t);
    }
    g_unlink(p);
}
static void formatted(Doc *d, const char *p) {
    S(text) = NULL;
    if (g_file_get_contents(p, &text, NULL, NULL)) {
        if (!gtk_text_view_get_editable(GTK_TEXT_VIEW(d->view))) {
            msg(d->s, "Editor changed • format again");
        } else {
            gtk_text_buffer_begin_user_action(buffer(d));
            GtkTextIter a, b;
            gtk_text_buffer_get_bounds(buffer(d), &a, &b);
            gtk_text_buffer_delete(buffer(d), &a, &b);
            gtk_text_buffer_insert(buffer(d), &a, text, -1);
            gtk_text_buffer_end_user_action(buffer(d));
            msg(d->s, "Valid JSON • review before saving");
        }
    }
    g_unlink(p);
}
static void format_buffer(W *w, Doc *d) {
    S(t) = content(d);
    S(input) = scratch("json");
    S(out) = scratch("json");
    if (g_file_set_contents(input, t, -1, NULL)) {
        d->serial = ++sequence;
        job(d->s, d, "format-json", out, (char *[]){input, NULL}, formatted);
    }
}
static void markdown(W *w, Doc *d) {
    S(t) = content(d);
    g_auto(GStrv) rows = g_strsplit(t, "\n", 10000);
    GString *m = g_string_new(NULL);
    for (char **i = rows; *i; i++) {
        const char *p = *i;
        int level = 0;
        while (*p == '#' && level < 6) {
            p++;
            level++;
        }
        if (*p != ' ') {
            level = 0;
            p = *i;
        }
        S(escaped) = g_markup_escape_text(p, -1);
        if (level)
            g_string_append_printf(m, "<span size='%s' weight='bold'>%s</span>\n",
                                   level == 1 ? "xx-large" : "large", escaped);
        else if (g_str_has_prefix(escaped, "- "))
            g_string_append_printf(m, "  •  %s\n", escaped + 2);
        else {
            g_auto(GStrv) parts = g_strsplit(escaped, "**", -1);
            for (int j = 0; parts[j]; j++) {
                if (j % 2 && parts[j + 1])
                    g_string_append_printf(m, "<b>%s</b>", parts[j]);
                else
                    g_string_append(m, parts[j]);
            }
            g_string_append_c(m, '\n');
        }
    }
    W *b = dialog(d->s, "Reading preview", 640, 550);
    W *l = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(l), m->str);
    gtk_label_set_selectable(GTK_LABEL(l), TRUE);
    gtk_label_set_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_label_set_yalign(GTK_LABEL(l), 0);
    APP(b, scroll(pad(l, 20)));
    g_string_free(m, TRUE);
}
