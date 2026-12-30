// Cell formulas use only direct numeric references, never a language evaluator.
static const char *cell(J *p, int x, int y) {
    char k[8];
    g_snprintf(k, sizeof k, "%c%d", 'A' + x, y + 1);
    const char *t = str(field(p, "cells"), k);
    return t ? t : "";
}
static gboolean parse_ref(const char *t, int *x, int *y, int *n) {
    char col;
    int row;
    if (sscanf(t, "%c%2d%n", &col, &row, n) != 2 || col < 'A' || col > 'H' || row < 1 || row > 20)
        return FALSE;
    *x = col - 'A';
    *y = row - 1;
    return TRUE;
}
static double number(J *p, int x, int y) {
    const char *t = cell(p, x, y);
    if (!*t)
        return 0;
    char *end;
    double v = g_ascii_strtod(t, &end);
    return end == t || *end || !isfinite(v) ? NAN : v;
}
static char *computed(J *p, int x, int y) {
    const char *t = cell(p, x, y);
    if (*t != '=')
        return g_strdup(t);
    S(form) = g_ascii_strup(t + 1, -1);
    int a, b, c, d, n = 0, m = 0;
    double result = NAN;
    gboolean minimum = g_str_has_prefix(form, "MIN("), maximum = g_str_has_prefix(form, "MAX("),
             average = g_str_has_prefix(form, "AVERAGE("), counting = g_str_has_prefix(form, "COUNT(");
    const char *start = minimum || maximum                   ? form + 4
                        : counting                           ? form + 6
                        : g_str_has_prefix(form, "SUM(")     ? form + 4
                        : g_str_has_prefix(form, "AVERAGE(") ? form + 8
                                                             : form;
    if (parse_ref(start, &a, &b, &n) && start[n] && parse_ref(start + n + 1, &c, &d, &m)) {
        const char *end = start + n + m + 1;
        if (start != form && start[n] == ':' && EQ(end, ")") && a <= c && b <= d) {
            result = 0;
            int count = 0;
            for (int i = a; i <= c; i++)
                for (int j = b; j <= d; j++)
                    if (*cell(p, i, j)) {
                        double value = number(p, i, j);
                        if (counting && !isfinite(value))
                            continue;
                        if (!isfinite(value))
                            return g_strdup("#VALUE!");
                        if (minimum || maximum)
                            result = !count ? value : minimum ? MIN(result, value) : MAX(result, value);
                        else
                            result += value;
                        count++;
                    }
            if (counting)
                result = count;
            else if (average)
                result = count ? result / count : NAN;
        } else if (start == form && !*end) {
            double left = number(p, a, b), right = number(p, c, d);
            switch (start[n]) {
            case '+':
                result = left + right;
                break;
            case '-':
                result = left - right;
                break;
            case '*':
                result = left * right;
                break;
            case '/':
                if (right)
                    result = left / right;
                break;
            }
        }
    }
    if (!isfinite(result))
        return g_strdup("#VALUE!");
    char buf[G_ASCII_DTOSTR_BUF_SIZE];
    return g_strdup(g_ascii_formatd(buf, sizeof buf, "%.10g", result));
}
static void sheet_draw(cairo_t *c, J *p, int w, int h, int paper) {
    double cw = (w - 72.) / 8, ch = (h - 102.) / 21;
    color(c, inks[paper]);
    typeset(c, *str(p, "body") ? str(p, "body") : "Sheet", 0, 18, 36, 20, w - 72, TRUE);
    for (int row = -1; row < 20; row++)
        for (int col = 0; col < 8; col++) {
            double x = 36 + col * cw, y = 65 + (row + 1) * ch;
            cairo_set_source_rgba(c, .55, .48, .5, .4);
            cairo_set_line_width(c, .6);
            cairo_rectangle(c, x, y, cw, ch);
            cairo_stroke(c);
            color(c, row < 0 ? tones[paper] : inks[paper]);
            S(t) = row < 0 ? F("%c", 'A' + col) : computed(p, col, row);
            typeset(c, t, 0, MIN(ch * .5, 12), x + 4, y + ch * .19, cw - 8, row < 1);
        }
}
static gboolean sheet_csv(J *p, const char *path) {
    GString *t = g_string_new(NULL);
    for (int row = 0; row < 20; row++) {
        for (int col = 0; col < 8; col++) {
            S(v) = computed(p, col, row);
            if (col)
                g_string_append_c(t, ',');
            g_string_append_c(t, '"');
            for (char *c = v; *c; c++) {
                if (*c == '"')
                    g_string_append_c(t, '"');
                g_string_append_c(t, *c);
            }
            g_string_append_c(t, '"');
        }
        g_string_append_c(t, '\n');
    }
    g_autoptr(GFile) f = g_file_new_for_path(path);
    g_autoptr(GFileOutputStream) o = g_file_create(f, G_FILE_CREATE_PRIVATE, NULL, NULL);
    gboolean ok = o &&
                  g_output_stream_write_all(G_OUTPUT_STREAM(o), t->str, t->len, NULL, NULL, NULL) &&
                  g_output_stream_close(G_OUTPUT_STREAM(o), NULL, NULL);
    g_string_free(t, TRUE);
    return ok;
}
static void studio_save(Studio *s);
static void remember_state(Studio *s);
static void cell_display(W *w, Studio *s) {
    int k = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "cell"));
    g_object_set_data(G_OBJECT(w), "edited", NULL);
    S(text) = computed(s->p, k % 8, k / 8);
    s->loading = TRUE;
    gtk_editable_set_text(GTK_EDITABLE(w), text);
    gtk_editable_select_region(GTK_EDITABLE(w), 0, 0);
    s->loading = FALSE;
}
static void leave_cell(GtkEventControllerFocus *ctrl, Studio *s) {
    cell_display(gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(ctrl)), s);
}
static void focus_cell(GtkEventControllerFocus *ctrl, Studio *s) {
    W *w = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(ctrl));
    int k = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "cell"));
    s->loading = TRUE;
    {
        gtk_editable_set_text(GTK_EDITABLE(w), cell(s->p, k % 8, k / 8));
        gtk_editable_select_region(GTK_EDITABLE(w), 0, -1);
    }
    s->loading = FALSE;
}
static void cell_edit(W *w, Studio *s) {
    if (s->loading)
        return;
    int k = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "cell"));
    if (!g_object_get_data(G_OBJECT(w), "edited")) {
        remember_state(s);
        g_object_set_data(G_OBJECT(w), "edited", GINT_TO_POINTER(1));
    }
    S(ref) = F("%c%d", 'A' + k % 8, k / 8 + 1);
    setj(field(s->p, "cells"), ref, js(TXT(w)));
    S(h) = F("%s   ·   %s", ref, TXT(w));
    gtk_label_set_text(GTK_LABEL(s->formula), h);
    s->loading = TRUE;
    for (W *r = CHILD(s->grid); r; r = NEXT(r))
        if (GTK_IS_ENTRY(r) && r != w) {
            int j = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(r), "cell"));
            if (*cell(s->p, j % 8, j / 8) == '=') {
                S(t) = computed(s->p, j % 8, j / 8);
                gtk_editable_set_text(GTK_EDITABLE(r), t);
                gtk_editable_select_region(GTK_EDITABLE(r), 0, 0);
            }
        }
    s->loading = FALSE;
    studio_save(s);
}
static W *sheet_ui(Studio *s) {
    W *b = box(1, 8);
    s->formula = cl(label("Select a cell   ·   =SUM(A1:A8)    =AVERAGE(B1:B8)    =A1*B1"), "muted");
    APP(b, s->formula);
    W *g = s->grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(g), 3);
    gtk_grid_set_column_spacing(GTK_GRID(g), 3);
    for (int i = 0; i < 8; i++) {
        S(t) = F("%c", 'A' + i);
        gtk_grid_attach(GTK_GRID(g), pad(label(t), 5), i + 1, 0, 1, 1);
    }
    for (int i = 0; i < 20; i++) {
        S(t) = F("%d", i + 1);
        gtk_grid_attach(GTK_GRID(g), pad(label(t), 5), 0, i + 1, 1, 1);
        for (int j = 0; j < 8; j++) {
            W *w = entry("");
            gtk_entry_set_max_length(GTK_ENTRY(w), 240);
            gtk_editable_set_width_chars(GTK_EDITABLE(w), 10);
            g_object_set_data(G_OBJECT(w), "cell", GINT_TO_POINTER(i * 8 + j));
            gtk_grid_attach(GTK_GRID(g), w, j + 1, i + 1, 1, 1);
            ON(w, "changed", cell_edit, s);
            GtkEventController *c = gtk_event_controller_focus_new();
            ON(c, "enter", focus_cell, s);
            ON(c, "leave", leave_cell, s);
            gtk_widget_add_controller(w, c);
        }
    }
    APP(b, scroll(g));
    return b;
}
