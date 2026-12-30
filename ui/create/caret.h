// Map rendered UTF-8 byte boundaries to the editor's source buffer. Pango indices
// are bytes, GTK offsets are characters, and emphasis delimiters have no glyph.
typedef struct {
    gboolean picking;
    double x, y, distance;
    int row, byte, end_row, end_byte, physical;
} PageCaret;

static int *page_offsets(const char *raw, const char *shown, int prefix) {
    int *offset = g_new0(int, strlen(shown) + 1);
    const char *p = raw + prefix;
    gboolean bullet = g_str_has_prefix(p, "- ");
    if (bullet)
        p += 2;
    for (const char *q = shown; *q; q = g_utf8_next_char(q)) {
        if (bullet && q - shown < 6) {
            offset[q - shown] = p - raw;
            continue;
        }
        gunichar glyph = g_utf8_get_char(q);
        if (glyph > 0xf0000 && glyph <= 0xf0040) {
            const char *end = strstr(p, "]]");
            if (end) {
                offset[q - shown] = p - raw;
                p = end + 2;
                continue;
            }
        }
        while (*p && g_utf8_get_char(p) != glyph)
            p = g_utf8_next_char(p);
        offset[q - shown] = p - raw;
        if (*p)
            p = g_utf8_next_char(p);
    }
    offset[strlen(shown)] = p - raw;
    return offset;
}
static int page_index(const int *offset, const char *text, int start, int end, int source) {
    int i = start;
    while (i < end && offset[i] < source)
        i = g_utf8_next_char(text + i) - text;
    return i;
}
static void page_line(cairo_t *c, PageCaret *caret, PangoLayoutLine *line, const int *offset,
                      int row, int part, int target, double x, double y, double height) {
    int start = line->start_index, end = start + line->length;
    const char *text = pango_layout_get_text(line->layout);
    if (caret->picking) {
        if (part != target)
            return;
        double distance = MAX(0., MAX(y - caret->y, caret->y - y - height));
        if (distance >= caret->distance)
            return;
        caret->distance = distance;
        int index = start, trailing = 0;
        pango_layout_line_x_to_index(line, (caret->x - x) * PANGO_SCALE, &index, &trailing);
        while (trailing-- > 0 && index < end)
            index = g_utf8_next_char(text + index) - text;
        caret->row = row;
        caret->byte = offset[CLAMP(index, start, end)];
        return;
    }
    if (row < caret->row || row > caret->end_row)
        return;
    int from = row == caret->row ? caret->byte : 0;
    int to = row == caret->end_row ? caret->end_byte : G_MAXINT;
    if (from == to) {
        if ((start && from < offset[start]) || (text[end] && from >= offset[end]))
            return;
        caret->physical = part;
    }
    if (part != target)
        return;
    int a = page_index(offset, text, start, end, from);
    int b = page_index(offset, text, start, end, to);
    cairo_save(c);
    if (from == to) {
        int left;
        pango_layout_line_index_to_x(line, a, FALSE, &left);
        cairo_set_source_rgb(c, .21, .52, .98);
        cairo_rectangle(c, x + (double)left / PANGO_SCALE, y, 1.6, height);
    } else if (a < b) {
        int *ranges, n;
        pango_layout_line_get_x_ranges(line, a, b, &ranges, &n);
        cairo_set_source_rgba(c, .25, .52, .98, .33);
        for (int i = 0; i < n; i++)
            cairo_rectangle(c, x + ranges[i * 2] / (double)PANGO_SCALE, y,
                            (ranges[i * 2 + 1] - ranges[i * 2]) / (double)PANGO_SCALE, height);
        g_free(ranges);
    }
    cairo_fill(c);
    cairo_restore(c);
}
