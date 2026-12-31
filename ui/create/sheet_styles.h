// The low bits combine emphasis and fill with one numeric display format.
enum { SHEET_BOLD = 1, SHEET_FILL = 2, SHEET_DECIMAL = 4, SHEET_PERCENT = 8, SHEET_DATE = 12 };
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
// Keep the underlying serial (including time fractions) for arithmetic.
static char *sheet_date(double serial, gboolean mac) {
    if (!isfinite(serial) || serial < 0 || serial >= (mac ? 2957004. : 2958466.))
        return g_strdup("####");
    guint days = (guint)serial;
    if (!mac && days == 60) return g_strdup("1900-02-29"); // Excel leap-year compatibility
    GDate date;
    g_date_clear(&date, 1);
    g_date_set_dmy(&date, mac ? 1 : 31, mac ? G_DATE_JANUARY : G_DATE_DECEMBER, mac ? 1904 : 1899);
    g_date_add_days(&date, days - (!mac && days > 60));
    return F("%04d-%02d-%02d", g_date_get_year(&date), g_date_get_month(&date), g_date_get_day(&date));
}
static char *cell_display_value(SheetBatch *batch, J *p, int col, int row, int style) {
    S(text) = sheet_value(batch, p, col, row);
    double value;
    if ((style & (SHEET_DECIMAL | SHEET_PERCENT)) && cell_numeric(p, col, row, text, &value)) {
        if ((style & 12) == SHEET_DATE) return sheet_date(value, integer(p, "date1904"));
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
