// Wrap each cell independently and split tall rows at shared line boundaries.
static gboolean table_row(cairo_t *c, const char *text, double margin, double width, double height,
                          double *y, int *part, int target, int paper, int face) {
    size_t n = strlen(text);
    if (n < 2 || *text != '|' || text[n - 1] != '|' || strstr(text, "[[image:"))
        return FALSE;
    S(inner) = g_strndup(text + 1, n - 2);
    g_auto(GStrv) cells = g_strsplit(inner, "|", 13);
    int count = MAX(1, (int)g_strv_length(cells));
    if (count > 12)
        return FALSE;
    double col = width / count;
    PangoLayout *layouts[12];
    GSList *lines[12];
    int total = 1;
    for (int i = 0; i < count; i++) {
        PangoLayout *l = layouts[i] = pango_cairo_create_layout(c);
        font(l, face, 11, FALSE);
        pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
        pango_layout_set_width(l, (col - 10) * PANGO_SCALE);
        pango_layout_set_text(l, cells[i] ?: "", -1);
        lines[i] = pango_layout_get_lines_readonly(l);
        total = MAX(total, pango_layout_get_line_count(l));
    }
    for (int line = 0; line < total;) {
        if (*y + 26 > height - margin ||
            (total * 18 + 8 <= height - 2 * margin && *y + total * 18 + 8 > height - margin)) {
            (*part)++;
            *y = margin;
        }
        int take = MIN(total - line, (int)((height - margin - *y - 8) / 18));
        double h = take * 18 + 8;
        for (int i = 0; i < count; i++) {
            double x = margin + col * i;
            if (*part == target) {
                color(c, tones[paper]);
                cairo_set_line_width(c, .65);
                cairo_rectangle(c, x, *y, col, h);
                cairo_stroke(c);
                color(c, inks[paper]);
            }
            for (int j = 0; j < take && lines[i]; j++, lines[i] = lines[i]->next)
                if (*part == target) {
                    cairo_move_to(c, x + 5, *y + 17 + j * 18);
                    pango_cairo_show_layout_line(c, lines[i]->data);
                }
        }
        *y += h;
        line += take;
    }
    for (int i = 0; i < count; i++)
        g_object_unref(layouts[i]);
    return TRUE;
}
