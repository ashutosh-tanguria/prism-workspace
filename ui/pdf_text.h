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
    gboolean loading, loaded;
    int stride, batch, remaining, direction;
    char *needle;
} PdfText;
static void word_free(gpointer data) {
    Word *w = data;
    g_free(w->text);
    g_free(w->fold);
}
static void pdf_text_free(gpointer data) {
    PdfText *t = data;
    g_array_unref(t->words);
    g_free(t->needle);
    g_free(t);
}
static Word *word(PdfText *t, int n) { return &g_array_index(t->words, Word, n); }
static void pdf_clear(PdfText *t) {
    t->first = t->last = t->anchor = -1;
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

static void pdf_batch(PdfText *, int);
static void pdf_scan(PdfText *t) {
    if (!t->needle || !EQ(t->needle, TXT(t->query)) || !gtk_widget_get_visible(t->search)) {
        t->remaining = 0;
        return;
    }
    S(q) = g_utf8_casefold(TXT(t->query), -1);
    g_strstrip(q);
    if (!*q) { t->remaining=0; gtk_label_set_text(GTK_LABEL(t->status),"Enter search text"); return; }
    char *out = q;
    for (char *p = q; *p; p++) {
        if (g_ascii_isspace(*p)) {
            if (out > q && out[-1] != ' ') *out++ = ' ';
        } else *out++ = *p;
    }
    *out = 0;
    g_auto(GStrv) terms = g_strsplit(q, " ", -1);
    int step = t->direction, n = t->words->len;
    int start = t->first < 0 ? (step == 1 ? -1 : n) : t->first;
    for (int j = 1; j <= n; j++) {
        int pos = start + step * j, end = pos;
        if (pos < 0 || pos >= n) break;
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
        t->remaining = 0;
        t->first = pos;
        t->last = end;
        Doc *d = t->d;
        S(status) = F("Page %d", w->page);
        gtk_label_set_text(GTK_LABEL(t->status), status);
        Flow *f = d->flow;
        if (f && f->columns) {
            flow_jump(f, w->page);
            if (f->offsets && f->rows) {
                int row = (w->page - 1) / f->columns, col = (w->page - 1) % f->columns;
                double h = flow_height(f, w->page), width = h * flow_ratio(f, w->page);
                double cell = MAX(1., (f->width - 16.) / f->columns) * d->zoom;
                double pan = (f->columns * .5 - col - .5) * cell + (.5 - w->x - w->w * .5) * width;
                flow_move(f, f->offsets[row] + 6 + h * (w->y + w->h * .5) - f->height * .4, pan);
            }
            gtk_widget_queue_draw(f->area);
        } else if (d->number != w->page) {
            d->number = w->page;
            render(d);
        } else
            gtk_widget_queue_draw(((Ink *)d->ink)->layer);
        return;
    }
    pdf_clear(t);
    if (--t->remaining > 0) {
        int batches = MAX(1, (t->d->count + t->stride - 1) / t->stride);
        pdf_batch(t, (t->batch + step + batches) % batches);
    } else gtk_label_set_text(GTK_LABEL(t->status), "No match");
}
static void pdf_find(W *b, PdfText *t) {
    if (!t->d->count) { gtk_label_set_text(GTK_LABEL(t->status),"Counting pages • retry shortly"); return; }
    if (!t->needle || !EQ(t->needle, TXT(t->query))) pdf_clear(t);
    g_free(t->needle);
    t->needle = g_strdup(TXT(t->query));
    t->direction = EQ(gtk_widget_get_tooltip_text(b), "Previous match") ? -1 : 1;
    t->remaining = MAX(1, (t->d->count + t->stride - 1) / t->stride) + (t->first >= 0);
    if (!t->loading) {
        if (!t->loaded) pdf_batch(t, t->batch);
        else pdf_scan(t);
    }
}
typedef struct { GWeakRef root; char *path; guint64 serial; } WordJob;
static void word_job_free(gpointer data) {
    WordJob *j = data;
    g_weak_ref_clear(&j->root);
    g_unlink(j->path);
    g_free(j->path);
    g_free(j);
}
static void words_parse(GTask *task, gpointer source, gpointer job, GCancellable *cancel) {
    WordJob *j = job;
    GStatBuf st;
    S(data) = NULL;
    if (g_stat(j->path, &st) || st.st_size > 16777216 || !g_file_get_contents(j->path, &data, NULL, NULL) ||
        !g_utf8_validate(data, -1, NULL)) {
        g_task_return_pointer(task, NULL, NULL);
        return;
    }
    GArray *words = g_array_new(FALSE, FALSE, sizeof(Word));
    g_array_set_clear_func(words, word_free);
    double width = 0, height = 0;
    char *cursor = data, *line;
    while ((line = strsep(&cursor, "\n")) ) {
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
        g_array_append_val(words, w);
        if (words->len > 100000) {
            g_array_unref(words);
            g_task_return_pointer(task, NULL, NULL);
            return;
        }
    }
    g_task_return_pointer(task, words, (GDestroyNotify)g_array_unref);
}
static void words_publish(GObject *source, GAsyncResult *result, gpointer data) {
    WordJob *j = g_task_get_task_data(G_TASK(result));
    g_autoptr(GObject) root = g_weak_ref_get(&j->root);
    Doc *d = root ? g_object_get_data(root, "doc") : NULL;
    if (!d || d->serial != j->serial || !d->text) return;
    PdfText *t = d->text;
    t->loading = FALSE;
    GArray *words = g_task_propagate_pointer(G_TASK(result), NULL);
    if (!words) {
        // Retry a dense window at finer granularity. The new partition still
        // spans the entire document in either direction, including wraparound.
        if (t->stride > 1) {
            t->stride /= 2;
            if (t->remaining) t->remaining = MAX(1, (d->count + t->stride - 1) / t->stride);
            int next = t->remaining ? 2*t->batch + (t->direction < 0) : MAX(0,d->number-1)/t->stride;
            pdf_batch(t, MIN(next, MAX(0,d->count-1)/t->stride));
            return;
        }
        t->remaining = 0;
        S(error) = F("Incomplete search • failed at page %d", t->batch * t->stride + 1);
        gtk_label_set_text(GTK_LABEL(t->status), error);
        return;
    }
    pdf_clear(t);
    g_array_unref(t->words);
    t->words = words;
    t->loaded = TRUE;
    gtk_label_set_text(GTK_LABEL(t->status),
        words->len ? "Drag to select" : "No text layer");
    if (t->remaining) pdf_scan(t);
    else pdf_index(d);
}
static void words_ready(Doc *d, const char *path) {
    WordJob *j = g_new0(WordJob, 1);
    g_weak_ref_init(&j->root, d->root);
    j->path = g_strdup(path);
    j->serial = d->serial;
    g_autoptr(GTask) task = g_task_new(NULL, NULL, words_publish, NULL);
    g_task_set_task_data(task, j, word_job_free);
    g_task_run_in_thread(task, words_parse);
}
static void pdf_batch(PdfText *t, int batch) {
    Doc *d = t->d;
    t->batch = batch;
    t->loading = TRUE;
    t->loaded = FALSE;
    int start = batch * t->stride + 1;
    S(first) = F("%d", start);
    S(last) = F("%d", MIN(100000, start + t->stride - 1));
    S(progress) = F("Reading %d / %d", start, d->count);
    gtk_label_set_text(GTK_LABEL(t->status), progress);
    S(path) = scratch("tsv");
    job(d->s, d, "words", path, (char *[]){d->pdf, first, last, NULL}, words_ready);
}
static void pdf_index(Doc *d) {
    PdfText *t = d->text;
    if (!t || !d->pdf || t->loading || t->remaining) return;
    int batch = MAX(0, d->number - 1) / t->stride;
    if (!t->loaded || (batch != t->batch && !gtk_widget_get_visible(t->search))) pdf_batch(t, batch);
}
static void pdf_search(Doc *d) {
    PdfText *t = d->text;
    gtk_widget_show(t->search);
    gtk_widget_grab_focus(t->query);
    pdf_index(d);
}
static int pdf_at_page(PdfText *t, int page, double x, double y) {
    guint lo = 0, hi = t->words->len;
    while (lo < hi) {
        guint mid = lo + (hi-lo)/2;
        if (word(t, mid)->page < page) lo = mid + 1;
        else hi = mid;
    }
    for (guint j = lo; j < t->words->len; j++) {
        Word *w = word(t, j);
        if (w->page != page) break;
        if (x >= w->x - .005 && x <= w->x + w->w + .005 &&
            y >= w->y - .005 && y <= w->y + w->h + .005)
            return j;
    }
    return -1;
}
static int pdf_at(PdfText *t, double x, double y) {
    Ink *i = t->d->ink;
    if (!i->w || !i->h) return -1;
    return pdf_at_page(t, t->d->number, (x-i->x)/i->w, (y-i->y)/i->h);
}
static void flow_actions(Flow *f, W *frame) {
    PdfText *t = f->d->text;
    if (!t) return;
    pdf_clear(t);
    W *actions = g_object_ref(t->actions);
    gtk_overlay_remove_overlay(GTK_OVERLAY(gtk_widget_get_parent(actions)), actions);
    gtk_overlay_add_overlay(GTK_OVERLAY(frame), actions);
    g_object_unref(actions);
}
static gboolean flow_select_start(Flow *f, double x, double y) {
    PdfText *t = f->d->text;
    pdf_clear(t);
    Ink *i = f->d->ink;
    Leaf *l = flow_ink_target(f, i, x, y);
    if (!l) return FALSE;
    t->sx = x; t->sy = y;
    t->anchor = pdf_at_page(t, l->number, (x-i->x)/i->w, (y-i->y)/i->h);
    return t->anchor >= 0;
}
static gboolean flow_select_drag(Flow *f, double dx, double dy, gboolean end) {
    PdfText *t = f->d->text;
    if (t->anchor < 0) return FALSE;
    Ink *i = f->d->ink;
    double x = t->sx + dx, y = t->sy + dy;
    Leaf *l = flow_ink_target(f, i, x, y);
    if (l && l->number == word(t,t->anchor)->page && hypot(dx,dy) > 3) {
        int j = pdf_at_page(t, l->number, (x-i->x)/i->w, (y-i->y)/i->h);
        if (j >= 0) {
            t->first = MIN(t->anchor,j);
            t->last = MAX(t->anchor,j);
            gtk_widget_queue_draw(f->area);
        }
    }
    if (end) {
        if (t->first >= 0) gtk_widget_show(t->actions);
        t->anchor = -1;
    }
    return TRUE;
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
    Flow *flow = t->d->flow;
    if (flow && flow->columns && (EQ(a, "Highlight") || EQ(a, "Underline") || EQ(a, "Comment"))) {
        int page = word(t, t->first)->page;
        Leaf *leaf = flow_leaf(flow, page, FALSE);
        if (!flow_bind_ink(flow, leaf)) { msg(t->d->s, "Return to the selected page"); return; }
        i->h = flow_height(flow, page);
        i->w = i->h * flow_ratio(flow, page);
    }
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
        i->before = g_strdup(encode(i->lines));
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
        ink_commit(i);
    }
    pdf_clear(t);
}
static void pdf_close(W *w, PdfText *t) {
    pdf_clear(t);
    t->remaining = 0;
    gtk_widget_hide(t->search);
    Flow *f=t->d->flow;
    gtk_widget_grab_focus(f && f->columns ? f->area : t->d->scroll);
    pdf_index(t->d);
}
static void pdf_attach(Doc *d, W *frame) {
    PdfText *t = d->text = g_new0(PdfText, 1);
    t->stride = 32;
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
