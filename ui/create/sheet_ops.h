// Sort whole selected rows by their leftmost selected cell. Keep equal keys
// stable, blanks last, and reject formula moves until relative translation exists.
typedef struct {
    int row;
    const char *raw;
    gboolean numeric;
    double value;
} SortRow;
static gint sheet_sort_cmp(gconstpointer a, gconstpointer b, gpointer data) {
    const SortRow *x = a, *y = b;
    if (!*x->raw != !*y->raw) return !*x->raw ? 1 : -1;
    int cmp = x->numeric != y->numeric ? (x->numeric ? -1 : 1)
              : x->numeric ? (x->value > y->value) - (x->value < y->value)
                           : g_utf8_collate(x->raw, y->raw);
    return cmp ? ((cmp > 0) - (cmp < 0)) * GPOINTER_TO_INT(data) : x->row - y->row;
}
static gboolean sheet_sort(J *p, SheetView *v, int order) {
    if (!sheet_range_ok(v) || v->matches || v->y == v->ay) return FALSE;
    int first = MIN(v->ay, v->y), left = MIN(v->ax, v->x);
    int count = ABS(v->y - v->ay) + 1, width = ABS(v->x - v->ax) + 1;
    g_autofree SortRow *rows = g_new0(SortRow, count);
    for (int i = 0; i < count; i++) {
        int row = first + i;
        for (int x = left; x < left + width; x++)
            if (EQ(cell_kind(p, x, row), "formula")) return FALSE;
        rows[i].row = row;
        rows[i].raw = cell(p, left, row);
        rows[i].numeric = cell_numeric(p, left, row, rows[i].raw, &rows[i].value);
    }
    g_qsort_with_data(rows, count, sizeof *rows, sheet_sort_cmp, GINT_TO_POINTER(order));
    J *maps[] = {field(p, "cells"), field(p, "cellTypes"), field(p, "cellStyles")};
    g_autofree J **values = g_new(J *, count);
    for (size_t m = 0; m < G_N_ELEMENTS(maps); m++) {
        if (!maps[m]) continue;
        for (int x = left; x < left + width; x++) {
            char key[12];
            for (int i = 0; i < count; i++) {
                sheet_key(key, x, rows[i].row);
                values[i] = json_object_get(field(maps[m], key));
            }
            for (int i = 0; i < count; i++) {
                sheet_key(key, x, first + i);
                if (values[i]) setj(maps[m], key, values[i]);
                else json_object_object_del(maps[m], key);
            }
        }
    }
    return TRUE;
}
static gboolean sheet_format(J *p, SheetView *v, int action) {
    if (!sheet_range_ok(v) || v->matches) return FALSE;
    if (!field(p, "cellStyles")) setj(p, "cellStyles", json_object_new_object());
    J *styles = field(p, "cellStyles");
    int anchor = cell_style(p, v->ax, v->ay);
    for (int y = MIN(v->ay,v->y); y <= MAX(v->ay,v->y); y++)
        for (int x = MIN(v->ax,v->x); x <= MAX(v->ax,v->x); x++) {
            char key[12];
            sheet_key(key, x, y);
            if (!field(field(p, "cells"), key)) continue;
            int style = integer(styles, key);
            if (action == SHEET_BOLD || action == SHEET_FILL)
                style = anchor & action ? style & ~action : style | action;
            else if (!action) style = 0;
            else style = (style & 3) | ((anchor & 12) == action ? 0 : action);
            if (style) setj(styles, key, json_object_new_int(style));
            else json_object_object_del(styles, key);
        }
    return TRUE;
}
static int sheet_filter(J *p, SheetView *v, const char *query, int *rows) {
    if (!sheet_range_ok(v) || !*query || v->matches) return 0;
    S(needle) = g_utf8_casefold(query, -1);
    g_auto(SheetBatch) batch = {.remaining = 1048576, .pages = v->pages};
    int n = 0;
    for (int y = MIN(v->ay,v->y); y <= MAX(v->ay,v->y); y++)
        for (int x = MIN(v->ax,v->x); x <= MAX(v->ax,v->x); x++) {
            S(text) = cell_display_value(&batch, p, x, y, cell_style(p, x, y));
            if (batch.remaining <= 0) return -1;
            S(folded) = g_utf8_casefold(text, -1);
            if (strstr(folded, needle)) {
                rows[n++] = y;
                break;
            }
        }
    return n;
}
// References are rewritten transactionally by sheet_change before moving sparse maps.
static gboolean sheet_shift(J *p, gboolean is_row, int at, int delta) {
    J *cells = field(p, "cells");
    if (!cells) return TRUE;
    int limit = is_row ? SHEET_ROWS : SHEET_COLS;
    if (at < 0 || at >= limit || (delta != 1 && delta != -1)) return FALSE;
    // Validate bounds and protect formulas in the affected region.
    json_object_object_foreach(cells, k, v) {
        (void)v;
        int x, y;
        if (!sheet_address(k, &x, &y)) return FALSE;
        int coord = is_row ? y : x;
        if (coord >= at) {
            if (delta > 0 && coord + delta >= limit) return FALSE;
        }
    }
    const char *names[] = {"cells", "cellTypes", "cellStyles"};
    for (size_t m = 0; m < G_N_ELEMENTS(names); m++) {
        J *src = field(p, names[m]);
        if (!src) continue;
        J *dst = json_object_new_object();
        json_object_object_foreach(src, k, v) {
            int x, y;
            if (!sheet_address(k, &x, &y)) continue;
            int coord = is_row ? y : x;
            if (delta < 0 && coord == at) continue;
            if (coord >= at) {
                if (is_row) y += delta;
                else x += delta;
            }
            char next[12];
            sheet_key(next, x, y);
            setj(dst, next, json_object_get(v));
        }
        setj(p, names[m], dst);
    }
    return TRUE;
}
#include "sheet_refs.h"
static void sheet_operate(W *w, Studio *s) {
    SheetView *v = sheet_view(s);
    int action = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "action"));
    if (action == -3) {
        if (v->matches) {
            sheet_unfilter(s);
            sheet_select(s, v->x, v->y, FALSE);
        } else {
            int n = sheet_filter(s->p, v, TXT(v->filter), v->rows);
            if (n <= 0) {
                msg(s->d->s, "No matches · select up to 8192 cells and enter filter text");
                return;
            }
            v->matches = n;
            gtk_button_set_label(GTK_BUTTON(v->apply), "Show all");
            gtk_widget_set_sensitive(v->filter, FALSE);
            gtk_editable_set_editable(GTK_EDITABLE(s->formula), FALSE);
            gtk_adjustment_set_upper(v->top, MAX(n, gtk_adjustment_get_page_size(v->top)));
            gtk_adjustment_set_value(v->top, 0);
            sheet_select(s, MIN(v->x, v->ax), 0, FALSE);
            S(note) = F("%d matching rows · read-only filter · exports include all rows", n);
            msg(s->d->s, note);
        }
    } else {
        if (v->matches || !sheet_range_ok(v)) {
            msg(s->d->s, "Show all rows and select up to 8192 cells");
            return;
        }
        if (action > -10) remember_state(s);
        if (action <= -10) {
            gboolean is_row = action == -10 || action == -11;
            int delta = (action == -10 || action == -12) ? 1 : -1;
            int at = is_row ? v->y : v->x;
            if (!sheet_change(s, (SheetChange){s->index, at, delta, is_row, NULL})) {
                msg(s->d->s, "Cannot shift a referenced cell out of the sheet or rewrite an unsupported formula");
                return;
            }
        } else if (action < 0) {
            if (!sheet_sort(s->p, v, action == -1 ? 1 : -1)) {
                msg(s->d->s, "Select two or more rows without formulas · sorts by leftmost column");
                return;
            }
        } else sheet_format(s->p, v, action);
        sheet_refresh(s);
        studio_schedule_save(s);
    }
    gtk_widget_grab_focus(s->grid);
}
static W *sheet_toolbar(Studio *s) {
    SheetView *v = sheet_view(s);
    W *bar = box(0, 4);
    const char *labels[] = {"B", "Fill", "0.00", "%", "Date", "Reset", "A ↑", "Z ↓", "+Row", "−Row", "+Col", "−Col"};
    const char *tips[] = {"Bold", "Highlight", "Two decimals", "Percent", "Calendar date", "Clear formatting",
                          "Sort selection by leftmost column · ascending",
                          "Sort selection by leftmost column · descending",
                          "Insert row above selection", "Delete selected row",
                          "Insert column before selection", "Delete selected column"};
    int actions[] = {SHEET_BOLD, SHEET_FILL, SHEET_DECIMAL, SHEET_PERCENT, SHEET_DATE, 0, -1, -2, -10, -11, -12, -13};
    for (size_t i = 0; i < G_N_ELEMENTS(actions); i++) {
        W *tool = btn(bar, NULL, labels[i], sheet_operate, s);
        gtk_widget_set_tooltip_text(tool, tips[i]);
        g_object_set_data(G_OBJECT(tool), "action", GINT_TO_POINTER(actions[i]));
    }
    const char *chart_actions[] = {"Remove chart","Column chart","Line chart","Pie chart","Doughnut","Horizontal bars"};
    for (int i = 0; i < G_N_ELEMENTS(chart_actions); i++) {
        W *tool = btn(bar,NULL,chart_actions[i],chart_select,s);
        g_object_set_data(G_OBJECT(tool),"chart",GINT_TO_POINTER(i));
    }
    W *freeze = btn(bar,NULL,"Freeze",sheet_freeze,s);
    gtk_widget_set_tooltip_text(freeze,"Freeze rows above and columns left of the selected cell");
    W *clear = btn(bar,NULL,"Unfreeze",sheet_freeze,s);
    g_object_set_data(G_OBJECT(clear),"clear",GINT_TO_POINTER(1));
    APP(bar, wide(v->filter = entry("Filter selection")));
    gtk_entry_set_max_length(GTK_ENTRY(v->filter), 128);
    v->apply = btn(bar, NULL, "Filter", sheet_operate, s);
    g_object_set_data(G_OBJECT(v->apply), "action", GINT_TO_POINTER(-3));
    g_object_set_data(G_OBJECT(v->filter), "action", GINT_TO_POINTER(-3));
    ON(v->filter, "activate", sheet_operate, s);
    return bar;
}
