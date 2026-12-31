// One bounded dependency walk per evaluation. No external references or scripting.
typedef struct {
    J *page, *pages;
    int index;
    GHashTable *memo; // referenced cells only, NULL value marks a cycle
    const char *error;
    int depth, steps;
} Calculation;
typedef struct { Calculation *calc; const char *cursor; } Formula;

static double formula_error(Calculation *c, const char *message) {
    if (!c->error) c->error = message;
    return 0;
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
    while (g_ascii_isupper(*f->cursor) && i < 3) key[i++] = *f->cursor++;
    eat_formula(f, '$');
    while (g_ascii_isdigit(*f->cursor) && i < 10) key[i++] = *f->cursor++;
    key[i] = 0;
    if (!sheet_address(key, &col, &row)) return -1;
    return (gint64)row * SHEET_COLS + col;
}
static double formula_expr(Formula *f, int priority);
static double evaluate_cell(Calculation *c, int sheet, gint64 pos) {
    if (sheet < 0 || pos < 0) return formula_error(c, "#REF!");
    gint64 k = (gint64)sheet * SHEET_ROWS * SHEET_COLS + pos;
    if (k < 0 || c->error) return formula_error(c, "#REF!");
    gpointer cached;
    if (g_hash_table_lookup_extended(c->memo, &k, NULL, &cached))
        return cached ? *(double *)cached : formula_error(c, "#CYCLE!");
    gint64 *key = g_new(gint64, 1);
    *key = k;
    g_hash_table_insert(c->memo, key, NULL);
    int x = pos % SHEET_COLS, y = pos / SHEET_COLS;
    int previous = c->index;
    J *previous_page = c->page;
    c->index = sheet;
    if (c->pages) c->page = at(c->pages,sheet);
    const char *raw = cell(c->page, x, y), *kind = cell_kind(c->page, x, y);
    double v = 0;
    if (EQ(kind, "formula")) {
        S(upper) = g_ascii_strup(raw + 1, -1);
        Formula f = {c, upper};
        v = formula_expr(&f, 0);
        if (peek_formula(&f)) formula_error(c, "#ERROR!");
    } else if (EQ(kind, "boolean")) v = EQ(raw, "TRUE");
    else if (EQ(kind, "error")) formula_error(c, raw);
    else if (*raw) {
        char *end;
        v = g_ascii_strtod(raw, &end);
        if (*end || end == raw) formula_error(c, "#VALUE!");
    }
    if (!isfinite(v)) formula_error(c, "#NUM!");
    c->index = previous;
    c->page = previous_page;
    g_hash_table_insert(c->memo, g_memdup2(&k, sizeof k), g_memdup2(&v, sizeof v));
    return v;
}
static double formula_atom(Formula *f) {
    Calculation *c = f->calc;
    if (eat_formula(f, '(')) {
        double value = formula_expr(f, 0);
        if (!eat_formula(f, ')')) return formula_error(c, "#ERROR!");
        return value;
    }
    if (eat_formula(f, '-')) return -formula_expr(f, 3);
    if (eat_formula(f, '+')) return formula_expr(f, 3);
    char ch = peek_formula(f);
    char qualifier[512];
    if (sheet_qualifier(f->cursor,qualifier)) {
        int index = formula_sheet(f);
        return evaluate_cell(c,index,formula_ref(f));
    }
    if (g_ascii_isdigit(ch) || ch == '.') {
        char *end;
        double v = g_ascii_strtod(f->cursor, &end);
        if (end == f->cursor || !isfinite(v)) return formula_error(c, "#NUM!");
        f->cursor = end;
        return v;
    }
    const char *names[] = {"SUM", "MIN", "MAX", "COUNT", "AVERAGE"};
    for (int op = 0; op < 5; op++) {
        if (!g_str_has_prefix(f->cursor, names[op]) || g_ascii_isdigit(f->cursor[strlen(names[op])])) continue;
        f->cursor += strlen(names[op]);
        if (!eat_formula(f, '(')) return formula_error(c, "#ERROR!");
        int index = formula_sheet(f);
        if (index < 0) return formula_error(c, "#REF!");
        J *target = c->pages ? at(c->pages,index) : c->page;
        gint64 a = formula_ref(f);
        if (a < 0 || !eat_formula(f, ':')) return formula_error(c, "#REF!");
        peek_formula(f);
        if (sheet_qualifier(f->cursor,qualifier) && formula_sheet(f) != index) return formula_error(c, "#REF!");
        gint64 b = formula_ref(f);
        if (b < a || b % SHEET_COLS < a % SHEET_COLS || !eat_formula(f, ')')) return formula_error(c, "#REF!");
        double result = 0;
        int n = 0;
        for (int y = a / SHEET_COLS; y <= b / SHEET_COLS; y++)
            for (int x = a % SHEET_COLS; x <= b % SHEET_COLS; x++) {
                if (++c->steps > 65536) return formula_error(c, "#LIMIT!");
                const char *raw = cell(target, x, y);
                if (!*raw) continue;
                const char *kind = cell_kind(target, x, y);
                if (EQ(kind, "text") || EQ(kind, "boolean") || EQ(kind, "date")) continue;
                if (!EQ(kind, "formula") && !EQ(kind, "error")) {
                    char *end;
                    g_ascii_strtod(raw, &end);
                    if (*end) continue;
                }
                double v = evaluate_cell(c, index, (gint64)y * SHEET_COLS + x);
                if (c->error) return 0;
                if (op == 1 || op == 2)
                    result = !n ? v : op == 1 ? MIN(result, v) : MAX(result, v);
                else result += v;
                n++;
            }
        if (op == 3) return n;
        if (op == 4) return n ? result / n : formula_error(c, "#DIV/0!");
        return result;
    }
    return evaluate_cell(c, c->index, formula_ref(f));
}
static double formula_expr(Formula *f, int priority) {
    Calculation *c = f->calc;
    if (c->depth >= 384 || ++c->steps > 65536) return formula_error(c, "#LIMIT!");
    c->depth++;
    double left = formula_atom(f);
    while (!c->error) {
        char op = peek_formula(f);
        int rank = op == '+' || op == '-' ? 1 : op == '*' || op == '/' ? 2 : 0;
        if (rank <= priority) break;
        f->cursor++;
        double right = formula_expr(f, rank);
        if (op == '/' && !right) { formula_error(c, "#DIV/0!"); break; }
        left = op == '+' ? left + right : op == '-' ? left - right :
               op == '*' ? left * right : left / right;
        if (!isfinite(left)) formula_error(c, "#NUM!");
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
        while (c.index < (int)len(batch->pages) && at(batch->pages,c.index) != p) c.index++;
        if (c.index == (int)len(batch->pages)) return g_strdup("#REF!");
    }
    double result = evaluate_cell(&c, c.index, (gint64)y * SHEET_COLS + x);
    batch->remaining -= c.steps + 1;
    if (c.error || g_hash_table_size(batch->memo) > 65536) g_hash_table_remove_all(batch->memo);
    char buf[G_ASCII_DTOSTR_BUF_SIZE];
    return g_strdup(c.error ? c.error : g_ascii_formatd(buf, sizeof buf, "%.10g", result));
}
static G_GNUC_UNUSED char *computed(J *p, int x, int y) {
    g_auto(SheetBatch) batch = {.remaining = 65536};
    return sheet_value(&batch, p, x, y);
}
