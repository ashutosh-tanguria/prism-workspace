// Excel's address space, stored sparsely. The project byte cap remains authoritative.
enum { SHEET_COLS = 16384, SHEET_ROWS = 1048576, SHEET_LIMIT = 200000 };
static gboolean sheet_address(const char *key, int *x, int *y) {
    int col = 0, row = 0;
    while (*key >= 'A' && *key <= 'Z') {
        col = col * 26 + *key++ - 'A' + 1;
        if (col > SHEET_COLS) return FALSE;
    }
    if (!col || *key < '1' || *key > '9') return FALSE;
    while (g_ascii_isdigit(*key)) {
        row = row * 10 + *key++ - '0';
        if (row > SHEET_ROWS) return FALSE;
    }
    *x = col - 1;
    *y = row - 1;
    return !*key;
}
static void sheet_key(char key[12], int x, int y) {
    char letters[4];
    int n = 0;
    do {
        letters[n++] = 'A' + x % 26;
        x = x / 26 - 1;
    } while (x >= 0 && n < 3);
    for (int i = 0; i < n; i++) key[i] = letters[n - 1 - i];
    if (y < 0) key[n] = 0;
    else g_snprintf(key + n, 12 - n, "%d", y + 1);
}
static gboolean sheet_valid(J *p, J *cells) {
    if (json_object_object_length(cells) > SHEET_LIMIT) return FALSE;
    int x, y;
    json_object_object_foreach(cells, k, v) {
        if (!sheet_address(k, &x, &y) || !bounded_text(cells, k, 1024)) return FALSE;
    }
    J *chart = field(p,"chart");
    if (chart && field(chart,"plot") && (!ordinal(chart,"plot",3) ||
        (integer(chart,"plot") && integer(chart,"line")) ||
        ((integer(chart,"plot")==1 || integer(chart,"plot")==2) && integer(chart,"series")>1))) return FALSE;
    if (chart && field(chart,"series") && (!ordinal(chart,"series",6) || integer(chart,"series")<1 ||
        integer(chart,"col")>=SHEET_COLS-integer(chart,"series"))) return FALSE;
    if (chart && (!ordinal(chart,"col",SHEET_COLS-2) || !ordinal(chart,"row",SHEET_ROWS-1)
        || !ordinal(chart,"count",256) || integer(chart,"count") < 1 || !ordinal(chart,"line",1)
        || integer(chart,"row")+integer(chart,"count") > SHEET_ROWS)) return FALSE;
    if (field(p, "frozenRows") && !ordinal(p, "frozenRows", SHEET_ROWS-1)) return FALSE;
    if (field(p, "frozenCols") && !ordinal(p, "frozenCols", SHEET_COLS-1)) return FALSE;
    if (field(p, "date1904") && !ordinal(p, "date1904", 1)) return FALSE;
    J *styles = field(p, "cellStyles");
    if (styles) {
        if (!json_object_is_type(styles, json_type_object)) return FALSE;
        json_object_object_foreach(styles, address, style) {
            if (!field(cells, address) || !ordinal(styles, address, 15)) return FALSE;
        }
    }
    J *types = field(p, "cellTypes");
    if (!types) return TRUE;
    if (!json_object_is_type(types, json_type_object)) return FALSE;
    json_object_object_foreach(types, name, type) {
        if (!field(cells, name) || !bounded_text(types, name, 8)) return FALSE;
        const char *t = json_object_get_string(type), *raw = str(cells, name);
        if (EQ(t, "formula") && *raw == '=') continue;
        if (EQ(t, "boolean") && (EQ(raw, "TRUE") || EQ(raw, "FALSE"))) continue;
        if (EQ(t, "number")) {
            char *end;
            double v = g_ascii_strtod(raw, &end);
            if (end != raw && !*end && isfinite(v)) continue;
        }
        if (EQ(t, "text") || EQ(t, "date") || EQ(t, "error") || (EQ(t, "blank") && !*raw)) continue;
        return FALSE;
    }
    return TRUE;
}
