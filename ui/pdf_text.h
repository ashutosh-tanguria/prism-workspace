// On-demand Poppler word boxes, in normalized page coordinates. No text in SQLite.
typedef struct {
    int page;
    double x, y, w, h;
    char *text, *fold;
} Word;
typedef struct {
    Doc *d;
    W *search, *query, *status, *actions;
    GArray *words;
    int first, last, anchor;
    double sx, sy;
} PdfText;
static void word_free(gpointer data) {
    Word *w = data;
    g_free(w->text);
    g_free(w->fold);
}
static void pdf_text_free(gpointer data) {
    PdfText *t = data;
    g_array_unref(t->words);
    g_free(t);
}
static Word *word(PdfText *t, int n) { return &g_array_index(t->words, Word, n); }
static void pdf_clear(PdfText *t) {
    t->first = t->last = -1;
    gtk_widget_hide(t->actions);
    gtk_widget_queue_draw(((Ink *)t->d->ink)->layer);
    Flow *f = t->d->flow;
    if (f && f->columns) gtk_widget_queue_draw(f->area);
}
static void pdf_selection(Ink *i, cairo_t *c) {
    PdfText *t = i->d->text;
    if (!t || t->first < 0)
        return;
    cairo_save(c);
    cairo_set_source_rgba(c, .18, .55, 1, .34);
    for (int j = t->first; j <= t->last; j++) {
        Word *w = word(t, j);
        if (w->page == i->d->number)
            cairo_rectangle(c, i->x + w->x * i->w, i->y + w->y * i->h, w->w * i->w, w->h * i->h);
    }
    cairo_fill(c);
    cairo_restore(c);
}
static void flow_pdf_selection(Doc *d, cairo_t *c, int page, int width, int height) {
    PdfText *t = d->text;
    if (!t || t->first < 0) return;
    cairo_save(c);
    cairo_set_source_rgba(c, .18, .55, 1, .34);
    for (int j = t->first; j <= t->last; j++) {
        Word *w = word(t, j);
        if (w->page == page) cairo_rectangle(c, w->x * width, w->y * height, w->w * width, w->h * height);
    }
    cairo_fill(c);
    cairo_restore(c);
}
static void pdf_find(W *b, PdfText *t) {
    if (!*TXT(t->query) || !t->words->len)
        return;
    S(q) = g_utf8_casefold(TXT(t->query), -1);
    g_auto(GStrv) terms = g_strsplit(q, " ", 64);
    int step = EQ(gtk_widget_get_tooltip_text(b), "Previous match") ? -1 : 1, n = t->words->len;
    int start = t->first < 0 ? (step == 1 ? -1 : n) : t->first;
    for (int j = 1; j <= n; j++) {
        int pos = (start + n + step * j) % n, end = pos;
        Word *w = word(t, pos);
        if (!strstr(w->fold, terms[0]))
            continue;
        int k = 1;
        while (terms[k] && end + 1 < n && word(t, end + 1)->page == w->page &&
               strstr(word(t, end + 1)->fold, terms[k])) {
            k++;
            end++;
        }
        if (terms[k])
            continue;
        t->first = pos;
        t->last = end;
        Doc *d = t->d;
        S(status) = F("Page %d", w->page);
        gtk_label_set_text(GTK_LABEL(t->status), status);
        Flow *f = d->flow;
        if (f && f->columns) {
            flow_jump(f, w->page);
            gtk_widget_queue_draw(f->area);
        } else if (d->number != w->page) {
            d->number = w->page;
            render(d);
        } else
            gtk_widget_queue_draw(((Ink *)d->ink)->layer);
        return;
    }
    pdf_clear(t);
    gtk_label_set_text(GTK_LABEL(t->status), "No match");
}
static void words_ready(Doc *d, const char *path) {
    PdfText *t = d->text;
    GStatBuf st;
    S(data) = NULL;
    if (g_stat(path, &st) || st.st_size > 16777216 || !g_file_get_contents(path, &data, NULL, NULL) ||
        !g_utf8_validate(data, -1, NULL)) {
        g_unlink(path);
        gtk_label_set_text(GTK_LABEL(t->status), "Cannot load text (16 MiB)");
        return;
    }
    g_unlink(path);
    g_array_set_size(t->words, 0);
    pdf_clear(t);
    double width = 0, height = 0;
    char *cursor = data, *line;
    while ((line = strsep(&cursor, "\n")) && t->words->len < 100000) {
        if (*line != '1' && *line != '5')
            continue;
        g_auto(GStrv) f = g_strsplit(line, "\t", 12);
        if (g_strv_length(f) != 12)
            continue;
        if (*line == '1') {
            width = g_ascii_strtod(f[8], NULL);
            height = g_ascii_strtod(f[9], NULL);
            continue;
        }
        if (width <= 0 || height <= 0 || !*f[11])
            continue;
        Word w = {atoi(f[1]),
                  g_ascii_strtod(f[6], NULL) / width,
                  g_ascii_strtod(f[7], NULL) / height,
                  g_ascii_strtod(f[8], NULL) / width,
                  g_ascii_strtod(f[9], NULL) / height,
                  NULL,
                  NULL};
        if (w.page < 1 || !(w.x >= 0 && w.y >= 0 && w.w >= 0 && w.h >= 0 && w.x <= 1 && w.y <= 1 &&
                            w.w <= 1 && w.h <= 1))
            continue;
        w.text = g_strdup(f[11]);
        w.fold = g_utf8_casefold(w.text, -1);
        g_array_append_val(t->words, w);
    }
    gtk_label_set_text(GTK_LABEL(t->status), t->words->len ? "Drag to select" : "No text layer");
    pdf_find(t->query, t);
}
static void pdf_search(Doc *d) {
    PdfText *t = d->text;
    gtk_widget_show(t->search);
    gtk_widget_grab_focus(t->query);
    if (!t->words->len) {
        gtk_label_set_text(GTK_LABEL(t->status), "Loading text…");
        S(path) = scratch("tsv");
        job(d->s, d, "words", path, (char *[]){d->pdf, NULL}, words_ready);
    }
}
static int pdf_at(PdfText *t, double x, double y) {
    Ink *i = t->d->ink;
    x = (x - i->x) / i->w;
    y = (y - i->y) / i->h;
    for (guint j = 0; j < t->words->len; j++) {
        Word *w = word(t, j);
        if (w->page == t->d->number && x >= w->x - .005 && x <= w->x + w->w + .005 &&
            y >= w->y - .005 && y <= w->y + w->h + .005)
            return j;
    }
    return -1;
}
static void pdf_begin(GtkGestureDrag *g, double x, double y, PdfText *t) {
    t->anchor = -1;
    if (gtk_widget_get_visible(((Ink *)t->d->ink)->palette))
        return;
    pdf_clear(t);
    t->sx = x;
    t->sy = y;
    t->anchor = pdf_at(t, x, y);
}
static void pdf_drag(GtkGestureDrag *g, double dx, double dy, PdfText *t) {
    if (t->anchor < 0)
        return;
    int j = pdf_at(t, t->sx + dx, t->sy + dy);
    if (j < 0)
        return;
    t->first = MIN(t->anchor, j);
    t->last = MAX(t->anchor, j);
    gtk_widget_queue_draw(((Ink *)t->d->ink)->layer);
}
static void pdf_end(GtkGestureDrag *g, double dx, double dy, PdfText *t) {
    if (t->anchor >= 0 && t->first >= 0 && hypot(dx, dy) > 3)
        gtk_widget_show(t->actions);
    t->anchor = -1;
}
static char *pdf_selected(PdfText *t) {
    GString *s = g_string_new("");
    for (int j = t->first; j <= t->last; j++) {
        if (j > t->first)
            g_string_append_c(s, ' ');
        g_string_append(s, word(t, j)->text);
    }
    return g_string_free(s, FALSE);
}
static void pdf_apply(W *b, PdfText *t) {
    if (t->first < 0)
        return;
    const char *a = gtk_widget_get_tooltip_text(b);
    S(text) = pdf_selected(t);
    Ink *i = t->d->ink;
    if (EQ(a, "Copy"))
        gdk_clipboard_set_text(gtk_widget_get_clipboard(b), text);
    else if (EQ(a, "Find")) {
        pdf_search(t->d);
        gtk_editable_set_text(GTK_EDITABLE(t->query), text);
        pdf_find(t->query, t);
        gtk_widget_hide(t->actions);
        return;
    } else if (EQ(a, "Shelf") || EQ(a, "Note")) {
        S(k) = F("Note:Selection %lld", (long long)g_get_real_time());
        if (!put(k, text))
            return;
        if (EQ(a, "Shelf")) {
            S(old) = get("shelf", "[]");
            J *list = json_tokener_parse(old);
            push(list, json_object_new_string(k));
            put("shelf", encode(list));
            json_object_put(list);
        }
    } else if (EQ(a, "Comment")) {
        if (!gtk_widget_get_visible(i->palette))
            palette_toggle(NULL, i);
        gtk_drop_down_set_selected(GTK_DROP_DOWN(i->tool), COMMENT);
        gtk_widget_grab_focus(i->note);
    } else {
        if (!i->lines || i->dragging || len(i->lines) + t->last - t->first + 1 > 4096)
            return;
        ink_snapshot(&i->undo, i);
        g_queue_clear_full(&i->redo, g_free);
        gboolean mark = EQ(a, "Highlight");
        for (int j = t->first; j <= t->last; j++) {
            Word *w = word(t, j);
            J *l = json_object_new_array(), *m = json_object_new_object();
            json_object_object_add(m, "tool", jd(mark ? MARK : UNDER));
            json_object_object_add(m, "color", jd(mark ? 1 : 0));
            json_object_object_add(m, "plane", jd(choice(i->plane)));
            json_object_object_add(m, "width",
                                   jd(mark ? MAX(1, round(w->h * i->h / i->w * 1000 / 6)) : 2));
            push(l, m);
            double y = w->y + w->h * (mark ? .5 : 1);
            push(l, jd(w->x));
            push(l, jd(y));
            push(l, jd(w->x + w->w));
            push(l, jd(y));
            push(i->lines, l);
        }
        ink_store(i);
    }
    pdf_clear(t);
}
static void pdf_close(W *w, PdfText *t) {
    pdf_clear(t);
    gtk_widget_hide(t->search);
}
static void pdf_attach(Doc *d, W *frame) {
    PdfText *t = d->text = g_new0(PdfText, 1);
    t->d = d;
    t->words = g_array_new(FALSE, FALSE, sizeof(Word));
    g_array_set_clear_func(t->words, word_free);
    t->first = t->last = t->anchor = -1;
    g_object_set_data_full(G_OBJECT(frame), "words", t, pdf_text_free);
    for (int j = 0; j < 2; j++) {
        W *b = cl(pad(box(0, 3), 12), "float");
        if (j) {
            gtk_overlay_add_overlay(GTK_OVERLAY(frame), b);
            gtk_widget_set_halign(b, GTK_ALIGN_CENTER);
            gtk_widget_set_valign(b, GTK_ALIGN_END);
        } else gtk_box_insert_child_after(BOX(d->root), b, d->bar);
        gtk_widget_hide(b);
        if (j) {
            t->actions = b;
            gtk_widget_set_margin_bottom(b, 70);
            const char *actions[] = {"Copy", "Highlight", "Underline", "Comment",
                                     "Note", "Shelf",     "Find",      NULL};
            for (int k = 0; actions[k]; k++)
                btn(b, NULL, actions[k], pdf_apply, t);
        } else {
            t->search = b;
            APP(b, t->query = entry("Find in PDF"));
            gtk_entry_set_max_length(GTK_ENTRY(t->query), 256);
            ON(t->query, "activate", pdf_find, t);
            APP(b, t->status = label(""));
            btn(b, "go-up-symbolic", "Previous match", pdf_find, t);
            btn(b, "go-down-symbolic", "Next match", pdf_find, t);
            btn(b, "window-close-symbolic", "Close search", pdf_close, t);
        }
    }
    GtkGesture *g = gtk_gesture_drag_new();
    ON(g, "drag-begin", pdf_begin, t);
    ON(g, "drag-update", pdf_drag, t);
    ON(g, "drag-end", pdf_end, t);
    gtk_widget_add_controller(d->surface, GTK_EVENT_CONTROLLER(g));
}
