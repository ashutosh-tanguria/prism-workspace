// One bounded dependency walk per evaluation. No external references or scripting.
typedef struct {
    gboolean is_str;
    double num;
    char str[1024];
} FVal;

typedef struct {
    J *page, *pages;
    int index;
    GHashTable *memo; // referenced cells only, NULL value marks a cycle
    const char *error;
    int depth, steps;
    gboolean skip; // Parse inactive IF/IFERROR branches without reading dependencies.
} Calculation;
typedef struct { Calculation *calc; const char *cursor; } Formula;

static FVal fv_num(double v) {
    FVal r = {0};
    r.num = v;
    return r;
}
static FVal fv_str(const char *s) {
    FVal r = {0};
    r.is_str = TRUE;
    if (s) g_strlcpy(r.str, s, sizeof r.str);
    return r;
}
static double formula_error(Calculation *c, const char *message) {
    if (!c->error) c->error = message;
    return 0;
}
static FVal fv_err(Calculation *c, const char *message) {
    formula_error(c, message);
    return fv_num(0);
}
static char *fv_to_str(FVal v, char buf[1024]) {
    if (v.is_str) { g_strlcpy(buf, v.str, 1024); return buf; }
    char tmp[G_ASCII_DTOSTR_BUF_SIZE];
    g_strlcpy(buf, g_ascii_formatd(tmp, sizeof tmp, "%.10g", v.num), 1024);
    return buf;
}
static double fv_to_num(Calculation *c, FVal v) {
    if (!v.is_str) return v.num;
    if (!*v.str) return 0;
    if (!g_ascii_strcasecmp(v.str, "TRUE")) return 1;
    if (!g_ascii_strcasecmp(v.str, "FALSE")) return 0;
    char *end;
    double d = g_ascii_strtod(v.str, &end);
    if (end == v.str || *end || !isfinite(d)) return formula_error(c, "#VALUE!");
    return d;
}
static gboolean fv_truthy(FVal v) {
    return v.is_str ? (!g_ascii_strcasecmp(v.str, "TRUE") || (*v.str && g_ascii_strcasecmp(v.str, "FALSE"))) : (v.num != 0);
}
static char peek_formula(Formula *f) {
    while (g_ascii_isspace(*f->cursor)) f->cursor++;
    return *f->cursor;
}
static gboolean eat_formula(Formula *f, char ch) {
    if (peek_formula(f) != ch) return FALSE;
    f->cursor++;
    return TRUE;
}
// Excel sheet qualifiers may be bare names or single-quoted with doubled apostrophes.
static const char *sheet_qualifier(const char *start, char name[512]) {
    const char *p = start;
    int n = 0;
    if (*p == 39) {
        p++;
        while (*p && n < 511) {
            if (*p == 39) {
                if (p[1] != 39) break;
                p++;
            }
            name[n++] = *p++;
        }
        if (*p != 39) return NULL;
        p++;
    } else {
        while (n < 511 && (g_ascii_isalnum(*p) || *p == '_' || *p == '.' || (guchar)*p >= 128))
            name[n++] = *p++;
    }
    name[n] = 0;
    return n && *p == '!' ? p + 1 : NULL;
}
static const char *sheet_title(J *pages, int index, char fallback[32]) {
    const char *title = str(at(pages,index), "body");
    if (title && *title) return title;
    g_snprintf(fallback, 32, "Sheet%d", index+1);
    return fallback;
}
static int sheet_lookup(J *pages, const char *name) {
    if (!pages) return -1;
    int found = -1;
    S(needle) = g_utf8_casefold(name,-1);
    for (int i = 0; i < (int)len(pages); i++) {
        char fallback[32];
        S(candidate) = g_utf8_casefold(sheet_title(pages,i,fallback),-1);
        if (EQ(candidate,needle)) {
            if (found >= 0) return -2;
            found = i;
        }
    }
    return found;
}
static int formula_sheet(Formula *f) {
    peek_formula(f);
    char name[512];
    const char *next = sheet_qualifier(f->cursor,name);
    if (!next) return f->calc->index;
    f->cursor = next;
    return sheet_lookup(f->calc->pages,name);
}
static gint64 formula_ref(Formula *f) {
    eat_formula(f, '$');
    peek_formula(f);
    char key[12];
    int i = 0, col, row;
    while (g_ascii_isalpha(*f->cursor) && i < 3) key[i++] = g_ascii_toupper(*f->cursor++);
    eat_formula(f, '$');
    while (g_ascii_isdigit(*f->cursor) && i < 10) key[i++] = *f->cursor++;
    key[i] = 0;
    if (!sheet_address(key, &col, &row)) return -1;
    return (gint64)row * SHEET_COLS + col;
}
// Convert calendar date to Excel serial (1900 epoch; adjust by -1462 for 1904).
static double excel_serial(int y, int m, int d, gboolean is1904) {
    while (m < 1) { m += 12; y--; }
    while (m > 12) { m -= 12; y++; }
    GDate *date = g_date_new_dmy(1, (GDateMonth)m, (GDateYear)CLAMP(y, 1, 9999));
    if (!date) return 0;
    gint64 julian = g_date_get_julian(date) + (d - 1);
    g_date_free(date);
    GDate *epoch = g_date_new_dmy(30, G_DATE_DECEMBER, 1899);
    gint64 ej = g_date_get_julian(epoch);
    g_date_free(epoch);
    double serial = (double)(julian - ej);
    return is1904 ? serial - 1462. : serial;
}
static gboolean serial_to_dmy(double serial, gboolean is1904, int *y, int *m, int *d) {
    double s = is1904 ? serial + 1462. : serial;
    if (s < 1 || s > 2958465) return FALSE;
    GDate *epoch = g_date_new_dmy(30, G_DATE_DECEMBER, 1899);
    gint64 j = g_date_get_julian(epoch) + (gint64)floor(s);
    g_date_free(epoch);
    GDate *out = g_date_new_julian((guint32)j);
    if (!out || !g_date_valid(out)) { if (out) g_date_free(out); return FALSE; }
    *y = g_date_get_year(out);
    *m = g_date_get_month(out);
    *d = g_date_get_day(out);
    g_date_free(out);
    return TRUE;
}
static gboolean criteria_match(Calculation *c, FVal cellv, FVal crit) {
    char cb[1024], vb[1024];
    fv_to_str(crit, cb);
    fv_to_str(cellv, vb);
    const char *op = "=";
    const char *rhs = cb;
    if (g_str_has_prefix(cb, "<=")) { op = "<="; rhs = cb + 2; }
    else if (g_str_has_prefix(cb, ">=")) { op = ">="; rhs = cb + 2; }
    else if (g_str_has_prefix(cb, "<>")) { op = "<>"; rhs = cb + 2; }
    else if (cb[0] == '<') { op = "<"; rhs = cb + 1; }
    else if (cb[0] == '>') { op = ">"; rhs = cb + 1; }
    else if (cb[0] == '=') { op = "="; rhs = cb + 1; }
    char *e1, *e2;
    double nv = g_ascii_strtod(vb, &e1), nr = g_ascii_strtod(rhs, &e2);
    gboolean both_num = *vb && !*e1 && *rhs && !*e2 && isfinite(nv) && isfinite(nr);
    int cmp = both_num ? ((nv > nr) - (nv < nr)) : g_ascii_strcasecmp(vb, rhs);
    if (EQ(op, "=")) return cmp == 0;
    if (EQ(op, "<>")) return cmp != 0;
    if (EQ(op, "<")) return cmp < 0;
    if (EQ(op, ">")) return cmp > 0;
    if (EQ(op, "<=")) return cmp <= 0;
    if (EQ(op, ">=")) return cmp >= 0;
    (void)c;
    return FALSE;
}
static FVal formula_expr_v(Formula *f, int priority);
static FVal evaluate_cell_v(Calculation *c, int sheet, gint64 pos) {
    if (c->skip && pos >= 0) return fv_num(0);
    if (sheet < 0 || pos < 0) return fv_err(c, "#REF!");
    gint64 k = (gint64)sheet * SHEET_ROWS * SHEET_COLS + pos;
    if (k < 0 || c->error) return fv_err(c, "#REF!");
    gpointer cached;
    if (g_hash_table_lookup_extended(c->memo, &k, NULL, &cached))
        return cached ? *(FVal *)cached : fv_err(c, "#CYCLE!");
    gint64 *key = g_new(gint64, 1);
    *key = k;
    g_hash_table_insert(c->memo, key, NULL);
    int x = pos % SHEET_COLS, y = pos / SHEET_COLS;
    int previous = c->index;
    J *previous_page = c->page;
    c->index = sheet;
    if (c->pages) c->page = at(c->pages, sheet);
    const char *raw = cell(c->page, x, y), *kind = cell_kind(c->page, x, y);
    FVal v = fv_num(0);
    if (EQ(kind, "formula")) {
        Formula f = {c, raw + 1};
        v = formula_expr_v(&f, 0);
        if (peek_formula(&f)) formula_error(c, "#ERROR!");
    } else if (EQ(kind, "boolean")) {
        v = fv_num(EQ(raw, "TRUE"));
    } else if (EQ(kind, "error")) {
        formula_error(c, raw);
    } else if (EQ(kind, "text")) {
        v = fv_str(raw);
    } else if (*raw) {
        char *end;
        double d = g_ascii_strtod(raw, &end);
        if (*end || end == raw) v = fv_str(raw);
        else v = fv_num(d);
    }
    if (!v.is_str && !isfinite(v.num)) formula_error(c, "#NUM!");
    c->index = previous;
    c->page = previous_page;
    g_hash_table_insert(c->memo, g_memdup2(&k, sizeof k), g_memdup2(&v, sizeof v));
    return v;
}
static gboolean parse_range_arg(Formula *f, int *sheet_out, gint64 *a_out, gint64 *b_out) {
    const char *save = f->cursor;
    char qualifier[512];
    int index = formula_sheet(f);
    gint64 a = formula_ref(f), b = a;
    if (a < 0) { f->cursor = save; return FALSE; }
    if (eat_formula(f, ':')) {
        peek_formula(f);
        if (sheet_qualifier(f->cursor, qualifier) && formula_sheet(f) != index) {
            formula_error(f->calc, "#REF!");
            return FALSE;
        }
        b = formula_ref(f);
        if (b < a || b % SHEET_COLS < a % SHEET_COLS) {
            formula_error(f->calc, "#REF!");
            return FALSE;
        }
    }
    char next = peek_formula(f);
    if (next != ',' && next != ')') { f->cursor = save; return FALSE; }
    *sheet_out = index;
    *a_out = a;
    *b_out = b;
    return TRUE;
}
static FVal formula_atom_v(Formula *f) {
    Calculation *c = f->calc;
    if (eat_formula(f, '(')) {
        FVal value = formula_expr_v(f, 0);
        if (!eat_formula(f, ')')) return fv_err(c, "#ERROR!");
        return value;
    }
    if (eat_formula(f, '-')) return fv_num(-fv_to_num(c, formula_expr_v(f, 4)));
    if (eat_formula(f, '+')) return fv_num(fv_to_num(c, formula_expr_v(f, 4)));
    char ch = peek_formula(f);
    if (ch == '"') {
        f->cursor++;
        char buf[1024];
        int n = 0;
        while (*f->cursor) {
            if (*f->cursor == '"') {
                if (f->cursor[1] == '"') {
                    if (n < 1023) buf[n++] = '"';
                    f->cursor += 2;
                    continue;
                }
                break;
            }
            if (n < 1023) buf[n++] = *f->cursor;
            f->cursor++;
        }
        if (*f->cursor != '"') return fv_err(c, "#ERROR!");
        f->cursor++;
        buf[n] = 0;
        return fv_str(buf);
    }
    char qualifier[512];
    if (sheet_qualifier(f->cursor, qualifier)) {
        int index = formula_sheet(f);
        return evaluate_cell_v(c, index, formula_ref(f));
    }
    if (g_ascii_isdigit(ch) || ch == '.') {
        char *end;
        double v = g_ascii_strtod(f->cursor, &end);
        if (end == f->cursor || !isfinite(v)) return fv_err(c, "#NUM!");
        f->cursor = end;
        return fv_num(v);
    }
    const char *start = f->cursor;
    while (g_ascii_isalpha(*f->cursor) || g_ascii_isdigit(*f->cursor)) f->cursor++;
    const char *end = f->cursor;
    if (end > start && eat_formula(f, '(')) {
        S(raw_name) = g_strndup(start, end - start);
        S(name) = g_ascii_strup(raw_name, -1);
        if (EQ(name, "IF")) {
            FVal test = formula_expr_v(f, 0);
            if (!eat_formula(f, ',')) return fv_err(c, "#ERROR!");
            gboolean truth = c->skip ? FALSE : fv_truthy(test);
            gboolean previous = c->skip;
            c->skip = previous || !truth;
            FVal yes = formula_expr_v(f, 0), no = fv_num(0);
            if (eat_formula(f, ',')) {
                c->skip = previous || truth;
                no = formula_expr_v(f, 0);
            }
            c->skip = previous;
            if (!eat_formula(f, ')')) return fv_err(c, "#ERROR!");
            return truth ? yes : no;
        }
        if (EQ(name, "IFERROR")) {
            const char *saved_err = c->error;
            c->error = NULL;
            FVal first = formula_expr_v(f, 0);
            gboolean failed = c->error != NULL;
            c->error = saved_err;
            if (!eat_formula(f, ',')) return fv_err(c, "#ERROR!");
            gboolean previous = c->skip;
            c->skip = previous || !failed;
            FVal fallback = formula_expr_v(f, 0);
            c->skip = previous;
            if (!eat_formula(f, ')')) return fv_err(c, "#ERROR!");
            return failed ? fallback : first;
        }
        if (EQ(name, "ISERROR")) {
            const char *saved_err = c->error;
            c->error = NULL;
            formula_expr_v(f, 0);
            gboolean failed = c->error != NULL;
            c->error = saved_err;
            if (!eat_formula(f, ')')) return fv_err(c, "#ERROR!");
            return fv_num(failed ? 1 : 0);
        }
        if (EQ(name, "ISBLANK") || EQ(name, "ISNUMBER") || EQ(name, "ISTEXT")) {
            int idx; gint64 a, b;
            gboolean ok = parse_range_arg(f, &idx, &a, &b);
            if (!ok) {
                FVal v = formula_expr_v(f, 0);
                if (!eat_formula(f, ')')) return fv_err(c, "#ERROR!");
                if (EQ(name, "ISBLANK")) return fv_num(v.is_str && !*v.str);
                if (EQ(name, "ISNUMBER")) return fv_num(!v.is_str);
                return fv_num(v.is_str);
            }
            if (!eat_formula(f, ')')) return fv_err(c, "#ERROR!");
            if (idx < 0) return fv_err(c, "#REF!");
            J *target = c->pages ? at(c->pages, idx) : c->page;
            const char *raw = cell(target, a % SHEET_COLS, a / SHEET_COLS);
            const char *kind = cell_kind(target, a % SHEET_COLS, a / SHEET_COLS);
            if (EQ(name, "ISBLANK")) return fv_num(!*raw);
            if (EQ(name, "ISNUMBER")) return fv_num(EQ(kind, "number") || (EQ(kind, "formula") && !evaluate_cell_v(c, idx, a).is_str));
            return fv_num(EQ(kind, "text") || (EQ(kind, "formula") && evaluate_cell_v(c, idx, a).is_str));
        }
        if (EQ(name, "PI")) {
            if (!eat_formula(f, ')')) return fv_err(c, "#ERROR!");
            return fv_num(G_PI);
        }
        if (EQ(name, "TODAY")) {
            if (!eat_formula(f, ')')) return fv_err(c, "#ERROR!");
            g_autoptr(GDateTime) now = g_date_time_new_now_local();
            gboolean is1904 = integer(c->page, "date1904") != 0;
            return fv_num(excel_serial(g_date_time_get_year(now), g_date_time_get_month(now), g_date_time_get_day_of_month(now), is1904));
        }
        if (EQ(name, "DATE")) {
            double y = fv_to_num(c, formula_expr_v(f, 0));
            if (!eat_formula(f, ',')) return fv_err(c, "#ERROR!");
            double m = fv_to_num(c, formula_expr_v(f, 0));
            if (!eat_formula(f, ',')) return fv_err(c, "#ERROR!");
            double d = fv_to_num(c, formula_expr_v(f, 0));
            if (!eat_formula(f, ')')) return fv_err(c, "#ERROR!");
            return fv_num(excel_serial((int)y, (int)m, (int)d, integer(c->page, "date1904") != 0));
        }
        if (EQ(name, "YEAR") || EQ(name, "MONTH") || EQ(name, "DAY")) {
            double s = fv_to_num(c, formula_expr_v(f, 0));
            if (!eat_formula(f, ')')) return fv_err(c, "#ERROR!");
            int y = 0, m = 0, d = 0;
            if (!serial_to_dmy(s, integer(c->page, "date1904") != 0, &y, &m, &d)) return fv_err(c, "#NUM!");
            return fv_num(EQ(name, "YEAR") ? y : EQ(name, "MONTH") ? m : d);
        }
        if (EQ(name, "CHOOSE")) {
            int pick = (int)fv_to_num(c, formula_expr_v(f, 0));
            if (pick < 1) return fv_err(c, "#VALUE!");
            FVal chosen = fv_num(0);
            int cur = 1;
            gboolean found = FALSE;
            while (eat_formula(f, ',')) {
                gboolean previous = c->skip;
                c->skip = previous || (cur != pick);
                FVal v = formula_expr_v(f, 0);
                c->skip = previous;
                if (cur == pick) { chosen = v; found = TRUE; }
                cur++;
            }
            if (!eat_formula(f, ')')) return fv_err(c, "#ERROR!");
            return found ? chosen : fv_err(c, "#VALUE!");
        }
        if (EQ(name, "CONCAT") || EQ(name, "CONCATENATE")) {
            GString *out = g_string_new("");
            do {
                int idx; gint64 a, b;
                if (parse_range_arg(f, &idx, &a, &b)) {
                    if (idx < 0) { g_string_free(out, TRUE); return fv_err(c, "#REF!"); }
                    for (int y = a / SHEET_COLS; y <= b / SHEET_COLS; y++)
                    for (int x = a % SHEET_COLS; x <= b % SHEET_COLS; x++) {
                        if (++c->steps > 65536) { g_string_free(out, TRUE); return fv_err(c, "#LIMIT!"); }
                        FVal v = evaluate_cell_v(c, idx, (gint64)y * SHEET_COLS + x);
                        char buf[1024];
                        if (out->len < 1023) g_string_append(out, fv_to_str(v, buf));
                    }
                } else {
                    FVal v = formula_expr_v(f, 0);
                    char buf[1024];
                    if (out->len < 1023) g_string_append(out, fv_to_str(v, buf));
                }
            } while (eat_formula(f, ','));
            if (!eat_formula(f, ')')) { g_string_free(out, TRUE); return fv_err(c, "#ERROR!"); }
            FVal r = fv_str(out->str);
            g_string_free(out, TRUE);
            return r;
        }
        if (EQ(name, "LEN") || EQ(name, "UPPER") || EQ(name, "LOWER") || EQ(name, "TRIM") || EQ(name, "VALUE")) {
            FVal v = formula_expr_v(f, 0);
            if (!eat_formula(f, ')')) return fv_err(c, "#ERROR!");
            char buf[1024]; fv_to_str(v, buf);
            if (EQ(name, "LEN")) return fv_num((double)g_utf8_strlen(buf, -1));
            if (EQ(name, "UPPER")) { S(u) = g_utf8_strup(buf, -1); return fv_str(u); }
            if (EQ(name, "LOWER")) { S(u) = g_utf8_strdown(buf, -1); return fv_str(u); }
            if (EQ(name, "TRIM")) {
                S(t) = g_strdup(buf);
                g_strstrip(t);
                return fv_str(t);
            }
            return fv_num(fv_to_num(c, fv_str(buf)));
        }
        if (EQ(name, "EXACT") || EQ(name, "FIND") || EQ(name, "LEFT") || EQ(name, "RIGHT")) {
            FVal a = formula_expr_v(f, 0);
            gboolean has_b = eat_formula(f, ',');
            FVal b = has_b ? formula_expr_v(f, 0) : fv_num(1);
            if (!eat_formula(f, ')')) return fv_err(c, "#ERROR!");
            char ab[1024], bb[1024];
            fv_to_str(a, ab); fv_to_str(b, bb);
            if (EQ(name, "EXACT")) return has_b ? fv_num(g_strcmp0(ab, bb) == 0) : fv_err(c, "#ERROR!");
            if (EQ(name, "FIND")) {
                if (!has_b) return fv_err(c, "#ERROR!");
                const char *hit = strstr(bb, ab);
                return hit ? fv_num((double)(g_utf8_pointer_to_offset(bb, hit) + 1)) : fv_err(c, "#VALUE!");
            }
            int n = MAX(0, (int)fv_to_num(c, b));
            int total = (int)g_utf8_strlen(ab, -1);
            n = MIN(n, total);
            if (EQ(name, "LEFT")) {
                const char *stop = g_utf8_offset_to_pointer(ab, n);
                S(sub) = g_strndup(ab, stop - ab);
                return fv_str(sub);
            } else {
                const char *begin = g_utf8_offset_to_pointer(ab, total - n);
                return fv_str(begin);
            }
        }
        if (EQ(name, "MID") || EQ(name, "SUBSTITUTE")) {
            FVal a = formula_expr_v(f, 0);
            if (!eat_formula(f, ',')) return fv_err(c, "#ERROR!");
            FVal b = formula_expr_v(f, 0);
            if (!eat_formula(f, ',')) return fv_err(c, "#ERROR!");
            FVal d = formula_expr_v(f, 0);
            if (!eat_formula(f, ')')) return fv_err(c, "#ERROR!");
            char ab[1024], bb[1024], db[1024];
            fv_to_str(a, ab);
            if (EQ(name, "MID")) {
                int s = (int)fv_to_num(c, b) - 1;
                int n = (int)fv_to_num(c, d);
                int total = (int)g_utf8_strlen(ab, -1);
                if (s < 0 || n < 0) return fv_err(c, "#VALUE!");
                s = MIN(s, total);
                n = MIN(n, total - s);
                const char *p0 = g_utf8_offset_to_pointer(ab, s);
                const char *p1 = g_utf8_offset_to_pointer(p0, n);
                S(sub) = g_strndup(p0, p1 - p0);
                return fv_str(sub);
            }
            fv_to_str(b, bb); fv_to_str(d, db);
            if (!*bb) return fv_str(ab);
            g_autoptr(GString) gs = g_string_new(ab);
            g_string_replace(gs, bb, db, 0);
            return fv_str(gs->str);
        }
        if (EQ(name, "COUNTIF") || EQ(name, "SUMIF") || EQ(name, "AVERAGEIF")) {
            int ridx, sidx = -1; gint64 ra, rb, sa = 0, sb = 0;
            if (!parse_range_arg(f, &ridx, &ra, &rb) || !eat_formula(f, ',')) return fv_err(c, "#ERROR!");
            FVal crit = formula_expr_v(f, 0);
            gboolean has_sum = eat_formula(f, ',');
            if (has_sum && !parse_range_arg(f, &sidx, &sa, &sb)) return fv_err(c, "#ERROR!");
            if (!eat_formula(f, ')')) return fv_err(c, "#ERROR!");
            if (ridx < 0 || (has_sum && sidx < 0)) return fv_err(c, "#REF!");
            int rw = (rb % SHEET_COLS) - (ra % SHEET_COLS) + 1;
            int rh = (rb / SHEET_COLS) - (ra / SHEET_COLS) + 1;
            int count = 0; double sum = 0;
            for (int dy = 0; dy < rh; dy++)
            for (int dx = 0; dx < rw; dx++) {
                if (++c->steps > 65536) return fv_err(c, "#LIMIT!");
                int rx = (ra % SHEET_COLS) + dx, ry = (ra / SHEET_COLS) + dy;
                FVal cv = evaluate_cell_v(c, ridx, (gint64)ry * SHEET_COLS + rx);
                if (!criteria_match(c, cv, crit)) continue;
                count++;
                if (!EQ(name, "COUNTIF")) {
                    int tx = has_sum ? (sa % SHEET_COLS) + dx : rx;
                    int ty = has_sum ? (sa / SHEET_COLS) + dy : ry;
                    FVal tv = evaluate_cell_v(c, has_sum ? sidx : ridx, (gint64)ty * SHEET_COLS + tx);
                    if (!tv.is_str) sum += tv.num;
                    else { char *e; double d = g_ascii_strtod(tv.str, &e); if (*tv.str && !*e) sum += d; }
                }
            }
            if (EQ(name, "COUNTIF")) return fv_num(count);
            if (EQ(name, "SUMIF")) return fv_num(sum);
            return count ? fv_num(sum / count) : fv_err(c, "#DIV/0!");
        }
        if (EQ(name, "INDEX")) {
            int idx; gint64 a, b;
            if (!parse_range_arg(f, &idx, &a, &b) || !eat_formula(f, ',')) return fv_err(c, "#ERROR!");
            int r = (int)fv_to_num(c, formula_expr_v(f, 0));
            int col = eat_formula(f, ',') ? (int)fv_to_num(c, formula_expr_v(f, 0)) : 1;
            if (!eat_formula(f, ')')) return fv_err(c, "#ERROR!");
            int rx = (a % SHEET_COLS) + col - 1, ry = (a / SHEET_COLS) + r - 1;
            if (idx < 0 || r < 1 || col < 1 || rx > (b % SHEET_COLS) || ry > (b / SHEET_COLS)) return fv_err(c, "#REF!");
            return evaluate_cell_v(c, idx, (gint64)ry * SHEET_COLS + rx);
        }
        if (EQ(name, "MATCH")) {
            FVal needle = formula_expr_v(f, 0);
            if (!eat_formula(f, ',')) return fv_err(c, "#ERROR!");
            int idx; gint64 a, b;
            if (!parse_range_arg(f, &idx, &a, &b)) return fv_err(c, "#ERROR!");
            if (eat_formula(f, ',')) formula_expr_v(f, 0); // accept match_type (exact used)
            if (!eat_formula(f, ')')) return fv_err(c, "#ERROR!");
            if (idx < 0) return fv_err(c, "#REF!");
            char nb[1024], vb[1024]; fv_to_str(needle, nb);
            int k = 1;
            for (int y = a / SHEET_COLS; y <= b / SHEET_COLS; y++)
            for (int x = a % SHEET_COLS; x <= b % SHEET_COLS; x++, k++) {
                if (++c->steps > 65536) return fv_err(c, "#LIMIT!");
                FVal v = evaluate_cell_v(c, idx, (gint64)y * SHEET_COLS + x);
                fv_to_str(v, vb);
                if (!g_ascii_strcasecmp(nb, vb)) return fv_num(k);
            }
            return fv_err(c, "#N/A");
        }
        if (EQ(name, "VLOOKUP") || EQ(name, "HLOOKUP")) {
            FVal needle = formula_expr_v(f, 0);
            if (!eat_formula(f, ',')) return fv_err(c, "#ERROR!");
            int idx; gint64 a, b;
            if (!parse_range_arg(f, &idx, &a, &b) || !eat_formula(f, ',')) return fv_err(c, "#ERROR!");
            int offset = (int)fv_to_num(c, formula_expr_v(f, 0));
            if (eat_formula(f, ',')) formula_expr_v(f, 0);
            if (!eat_formula(f, ')')) return fv_err(c, "#ERROR!");
            if (idx < 0) return fv_err(c, "#REF!");
            char nb[1024], vb[1024]; fv_to_str(needle, nb);
            int x0 = a % SHEET_COLS, y0 = a / SHEET_COLS, x1 = b % SHEET_COLS, y1 = b / SHEET_COLS;
            if (EQ(name, "VLOOKUP")) {
                if (offset < 1 || x0 + offset - 1 > x1) return fv_err(c, "#REF!");
                for (int y = y0; y <= y1; y++) {
                    if (++c->steps > 65536) return fv_err(c, "#LIMIT!");
                    fv_to_str(evaluate_cell_v(c, idx, (gint64)y * SHEET_COLS + x0), vb);
                    if (!g_ascii_strcasecmp(nb, vb))
                        return evaluate_cell_v(c, idx, (gint64)y * SHEET_COLS + x0 + offset - 1);
                }
            } else {
                if (offset < 1 || y0 + offset - 1 > y1) return fv_err(c, "#REF!");
                for (int x = x0; x <= x1; x++) {
                    if (++c->steps > 65536) return fv_err(c, "#LIMIT!");
                    fv_to_str(evaluate_cell_v(c, idx, (gint64)y0 * SHEET_COLS + x), vb);
                    if (!g_ascii_strcasecmp(nb, vb))
                        return evaluate_cell_v(c, idx, (gint64)(y0 + offset - 1) * SHEET_COLS + x);
                }
            }
            return fv_err(c, "#N/A");
        }
        const char *aggregates[] = {"SUM","MIN","MAX","COUNT","AVERAGE","PRODUCT","AND","OR",NULL};
        int op = 0;
        while (aggregates[op] && !EQ(name, aggregates[op])) op++;
        if (!aggregates[op]) {
            double x = fv_to_num(c, formula_expr_v(f, 0));
            gboolean binary = EQ(name,"ROUND") || EQ(name,"MOD") || EQ(name,"POWER") ||
                EQ(name,"ROUNDUP") || EQ(name,"ROUNDDOWN");
            if (binary && !eat_formula(f, ',')) return fv_err(c, "#ERROR!");
            double y = binary ? fv_to_num(c, formula_expr_v(f, 0)) : 0;
            if (!eat_formula(f, ')')) return fv_err(c, "#ERROR!");
            if (c->skip) return fv_num(0);
            double value;
            if (EQ(name,"ABS")) value = fabs(x);
            else if (EQ(name,"INT")) value = floor(x);
            else if (EQ(name,"NOT")) value = !x;
            else if (EQ(name,"SQRT")) value = x < 0 ? formula_error(c,"#NUM!") : sqrt(x);
            else if (EQ(name,"POWER")) value = pow(x, y);
            else if (EQ(name,"MOD")) {
                if (!y) return fv_err(c,"#DIV/0!");
                value = fmod(x, y);
                if (value && signbit(value) != signbit(y)) value += y;
            } else if (EQ(name,"ROUND")) {
                if (fabs(y) > 308) return fv_err(c,"#NUM!");
                double scale = pow(10, trunc(y));
                value = round(x * scale) / scale;
            } else if (EQ(name,"ROUNDUP") || EQ(name,"ROUNDDOWN")) {
                if (fabs(y) > 308) return fv_err(c,"#NUM!");
                double scale = pow(10, trunc(y));
                double scaled = x * scale;
                value = (EQ(name,"ROUNDUP") ? copysign(ceil(fabs(scaled) - 1e-12), scaled) : trunc(scaled)) / scale;
            } else if (EQ(name,"EXP")) value = exp(x);
            else if (EQ(name,"LN")) value = x <= 0 ? formula_error(c,"#NUM!") : log(x);
            else if (EQ(name,"LOG10")) value = x <= 0 ? formula_error(c,"#NUM!") : log10(x);
            else if (EQ(name,"SIGN")) value = (x > 0) - (x < 0);
            else if (EQ(name,"TRUNC")) value = trunc(x);
            else if (EQ(name,"CEILING")) value = ceil(x);
            else if (EQ(name,"FLOOR")) value = floor(x);
            else if (EQ(name,"SIN")) value = sin(x);
            else if (EQ(name,"COS")) value = cos(x);
            else if (EQ(name,"TAN")) value = tan(x);
            else if (EQ(name,"ASIN")) value = fabs(x) > 1 ? formula_error(c,"#NUM!") : asin(x);
            else if (EQ(name,"ACOS")) value = fabs(x) > 1 ? formula_error(c,"#NUM!") : acos(x);
            else if (EQ(name,"ATAN")) value = atan(x);
            else if (EQ(name,"RADIANS")) value = x * G_PI / 180.;
            else if (EQ(name,"DEGREES")) value = x * 180. / G_PI;
            else return fv_err(c, "#NAME?");
            return isfinite(value) ? fv_num(value) : fv_err(c, "#NUM!");
        }
        double result = 0;
        int n = 0;
        do {
            peek_formula(f);
            const char *arg = f->cursor;
            int index; gint64 a = 0, b = 0;
            gboolean ref = parse_range_arg(f, &index, &a, &b);
            double scalar = 0;
            if (!ref) {
                f->cursor = arg;
                scalar = fv_to_num(c, formula_expr_v(f, 0));
                index = c->index;
            }
            if (c->error) return fv_num(0);
            if (c->skip) continue;
            if (ref && index < 0) return fv_err(c, "#REF!");
            J *target = ref && c->pages ? at(c->pages, index) : c->page;
            for (int y = a / SHEET_COLS; y <= b / SHEET_COLS; y++)
            for (int x = a % SHEET_COLS; x <= b % SHEET_COLS; x++) {
                if (++c->steps > 65536) return fv_err(c, "#LIMIT!");
                double v = scalar;
                if (ref) {
                    const char *raw = cell(target, x, y), *kind = cell_kind(target, x, y);
                    if (!*raw || EQ(kind,"text") || (op < 6 && EQ(kind,"boolean")) || EQ(kind,"date")) continue;
                    if (!EQ(kind,"formula") && !EQ(kind,"error") && !EQ(kind,"boolean")) {
                        char *last;
                        g_ascii_strtod(raw, &last);
                        if (*last) continue;
                    }
                    FVal cv = evaluate_cell_v(c, index, (gint64)y * SHEET_COLS + x);
                    if (c->error) return fv_num(0);
                    if (cv.is_str) continue;
                    v = cv.num;
                }
                switch (op) {
                case 1: result = n ? MIN(result, v) : v; break;
                case 2: result = n ? MAX(result, v) : v; break;
                case 3: break;
                case 5: result = n ? result * v : v; break;
                case 6: result = (!n || result) && v; break;
                case 7: result = result || v; break;
                default: result += v;
                }
                n++;
            }
        } while (eat_formula(f, ','));
        if (!eat_formula(f, ')')) return fv_err(c, "#ERROR!");
        if (c->skip) return fv_num(0);
        if (op == 3) return fv_num(n);
        if (op == 4) return n ? fv_num(result / n) : fv_err(c, "#DIV/0!");
        if (!isfinite(result)) return fv_err(c, "#NUM!");
        return fv_num(result);
    }
    f->cursor = start;
    gint64 ref = formula_ref(f);
    if (ref < 0) {
        if (!g_ascii_strcasecmp(start, "TRUE") || (end - start == 4 && !g_ascii_strncasecmp(start, "TRUE", 4))) { f->cursor = end; return fv_num(1); }
        if (end - start == 5 && !g_ascii_strncasecmp(start, "FALSE", 5)) { f->cursor = end; return fv_num(0); }
        return fv_err(c, "#REF!");
    }
    return evaluate_cell_v(c, c->index, ref);
}
static FVal formula_expr_v(Formula *f, int priority) {
    Calculation *c = f->calc;
    if (c->depth >= 384 || ++c->steps > 65536) return fv_err(c, "#LIMIT!");
    c->depth++;
    FVal left = formula_atom_v(f);
    while (!c->error) {
        char op = peek_formula(f);
        if (op == '%') { f->cursor++; left = fv_num(fv_to_num(c, left) / 100); continue; }
        int rank = op == '^' ? 4 : op == '*' || op == '/' ? 3 : op == '+' || op == '-' ? 2 :
            op == '&' ? 2 : op == '<' || op == '>' || op == '=' ? 1 : 0;
        if (rank <= priority) break;
        f->cursor++;
        gboolean equal = (op == '<' || op == '>') && eat_formula(f, '=');
        gboolean different = op == '<' && !equal && eat_formula(f, '>');
        FVal right = formula_expr_v(f, rank);
        if (c->skip) { left = fv_num(0); continue; }
        if (op == '&') {
            char lb[1024], rb[1024];
            fv_to_str(left, lb); fv_to_str(right, rb);
            GString *gs = g_string_new(lb);
            if (gs->len < 1023) g_string_append(gs, rb);
            left = fv_str(gs->str);
            g_string_free(gs, TRUE);
            continue;
        }
        if (op == '=' || op == '<' || op == '>') {
            int cmp;
            if (left.is_str || right.is_str) {
                char lb[1024], rb[1024];
                fv_to_str(left, lb); fv_to_str(right, rb);
                cmp = g_ascii_strcasecmp(lb, rb);
            } else {
                cmp = (left.num > right.num) - (left.num < right.num);
            }
            double res = op == '=' ? cmp == 0 : different ? cmp != 0 : op == '<' ? (equal ? cmp <= 0 : cmp < 0) : (equal ? cmp >= 0 : cmp > 0);
            left = fv_num(res);
            continue;
        }
        double ln = fv_to_num(c, left), rn = fv_to_num(c, right);
        if (op == '/' && !rn) { formula_error(c, "#DIV/0!"); break; }
        switch (op) {
        case '+': ln += rn; break;
        case '-': ln -= rn; break;
        case '*': ln *= rn; break;
        case '/': ln /= rn; break;
        case '^': ln = pow(ln, rn); break;
        }
        if (!isfinite(ln)) formula_error(c, "#NUM!");
        left = fv_num(ln);
    }
    c->depth--;
    return left;
}
// Cache successful dependency walks for a single paint or export pass.
// Errors clear any in-progress markers before evaluating an unrelated formula.
typedef struct {
    GHashTable *memo;
    int remaining;
    J *pages;
} SheetBatch;
static void sheet_batch_clear(SheetBatch *batch) {
    g_clear_pointer(&batch->memo, g_hash_table_unref);
}
G_DEFINE_AUTO_CLEANUP_CLEAR_FUNC(SheetBatch, sheet_batch_clear)
static char *sheet_value(SheetBatch *batch, J *p, int x, int y) {
    const char *raw = cell(p, x, y);
    if (*raw != '=' || !EQ(cell_kind(p, x, y), "formula")) return g_strdup(raw);
    if (batch->remaining <= 0) return g_strdup("#LIMIT!");
    if (!batch->memo)
        batch->memo = g_hash_table_new_full(g_int64_hash, g_int64_equal, g_free, g_free);
    Calculation c = {.page = p, .pages = batch->pages, .memo = batch->memo};
    if (batch->pages) {
        while (c.index < (int)len(batch->pages) && at(batch->pages, c.index) != p) c.index++;
        if (c.index == (int)len(batch->pages)) return g_strdup("#REF!");
    }
    FVal result = evaluate_cell_v(&c, c.index, (gint64)y * SHEET_COLS + x);
    batch->remaining -= c.steps + 1;
    if (c.error || g_hash_table_size(batch->memo) > 65536) g_hash_table_remove_all(batch->memo);
    if (c.error) return g_strdup(c.error);
    if (result.is_str) return g_strdup(result.str);
    char buf[G_ASCII_DTOSTR_BUF_SIZE];
    return g_strdup(g_ascii_formatd(buf, sizeof buf, "%.10g", result.num));
}
static G_GNUC_UNUSED char *computed(J *p, int x, int y) {
    g_auto(SheetBatch) batch = {.remaining = 65536};
    return sheet_value(&batch, p, x, y);
}
