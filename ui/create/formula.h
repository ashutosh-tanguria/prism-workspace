// One bounded dependency walk per evaluation. No external references or scripting.
typedef struct {
    J *page;
    unsigned char state[160]; // unseen, evaluating, cached
    double value[160];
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
static int formula_ref(Formula *f) {
    eat_formula(f, '$');
    char col = peek_formula(f);
    if (col < 'A' || col > 'H') return -1;
    f->cursor++;
    eat_formula(f, '$');
    if (*f->cursor < '1' || *f->cursor > '9') return -1;
    int row = *f->cursor++ - '0';
    if (g_ascii_isdigit(*f->cursor)) row = row * 10 + *f->cursor++ - '0';
    return row > 20 ? -1 : (row - 1) * 8 + col - 'A';
}
static double formula_expr(Formula *f, int priority);
static double evaluate_cell(Calculation *c, int k) {
    if (k < 0 || k >= 160) return formula_error(c, "#REF!");
    if (c->state[k] == 1) return formula_error(c, "#CYCLE!");
    if (c->state[k] == 2) return c->value[k];
    c->state[k] = 1;
    const char *raw = cell(c->page, k % 8, k / 8);
    double v = 0;
    if (*raw == '=') {
        S(upper) = g_ascii_strup(raw + 1, -1);
        Formula f = {c, upper};
        v = formula_expr(&f, 0);
        if (peek_formula(&f)) formula_error(c, "#ERROR!");
    } else if (*raw) {
        char *end;
        v = g_ascii_strtod(raw, &end);
        if (*end || end == raw) formula_error(c, "#VALUE!");
    }
    if (!isfinite(v)) formula_error(c, "#NUM!");
    c->state[k] = 2;
    return c->value[k] = v;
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
    if (g_ascii_isdigit(ch) || ch == '.') {
        char *end;
        double v = g_ascii_strtod(f->cursor, &end);
        if (end == f->cursor || !isfinite(v)) return formula_error(c, "#NUM!");
        f->cursor = end;
        return v;
    }
    const char *names[] = {"SUM", "MIN", "MAX", "COUNT", "AVERAGE"};
    for (int op = 0; op < 5; op++) {
        if (!g_str_has_prefix(f->cursor, names[op])) continue;
        f->cursor += strlen(names[op]);
        if (!eat_formula(f, '(')) return formula_error(c, "#ERROR!");
        int a = formula_ref(f);
        if (a < 0 || !eat_formula(f, ':')) return formula_error(c, "#REF!");
        int b = formula_ref(f);
        if (b < a || b % 8 < a % 8 || !eat_formula(f, ')')) return formula_error(c, "#REF!");
        double result = 0;
        int n = 0;
        for (int y = a / 8; y <= b / 8; y++)
            for (int x = a % 8; x <= b % 8; x++) {
                if (++c->steps > 65536) return formula_error(c, "#LIMIT!");
                const char *raw = cell(c->page, x, y);
                if (!*raw) continue;
                if (*raw != '=') {
                    char *end;
                    g_ascii_strtod(raw, &end);
                    if (*end) continue;
                }
                double v = evaluate_cell(c, y * 8 + x);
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
    return evaluate_cell(c, formula_ref(f));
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
static char *computed(J *p, int x, int y) {
    const char *raw = cell(p, x, y);
    if (*raw != '=') return g_strdup(raw);
    Calculation c = {.page = p};
    double result = evaluate_cell(&c, y * 8 + x);
    char buf[G_ASCII_DTOSTR_BUF_SIZE];
    return g_strdup(c.error ? c.error : g_ascii_formatd(buf, sizeof buf, "%.10g", result));
}
