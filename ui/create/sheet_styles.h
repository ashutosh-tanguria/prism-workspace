// The low bits combine emphasis and fill with one numeric display format.
enum { SHEET_BOLD = 1, SHEET_FILL = 2, SHEET_DECIMAL = 4, SHEET_PERCENT = 8 };
static int cell_style(J *page, int col, int row) {
    char key[12];
    sheet_key(key, col, row);
    return integer(field(page, "cellStyles"), key);
}
static gboolean cell_numeric(J *p, int col, int row, const char *text, double *value) {
    const char *kind = cell_kind(p, col, row);
    if (!EQ(kind, "number") && !EQ(kind, "formula") && !EQ(kind, "auto")) return FALSE;
    char *end;
    *value = g_ascii_strtod(text, &end);
    return end != text && !*end && isfinite(*value);
}
static char *cell_display_value(SheetBatch *batch, J *p, int col, int row, int style) {
    S(text) = sheet_value(batch, p, col, row);
    double value;
    if ((style & (SHEET_DECIMAL | SHEET_PERCENT)) && cell_numeric(p, col, row, text, &value)) {
        if (style & SHEET_PERCENT) value *= 100;
        if (isfinite(value)) {
            char buf[352];
            g_ascii_formatd(buf, sizeof buf, "%.2f", value);
            return F("%s%s", buf, style & SHEET_PERCENT ? "%" : "");
        }
    }
    return g_steal_pointer(&text);
}
static void cell_fill(cairo_t *c, int style, double x, double y, double w, double h) {
    if (style & SHEET_FILL) {
        cairo_set_source_rgba(c, .98, .73, .13, .32);
        cairo_rectangle(c, x, y, w, h);
        cairo_fill(c);
    }
}
