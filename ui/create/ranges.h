// Copy displayed values as TSV. A paste is all-or-nothing and never executes
// formulas supplied by other applications.
enum { RANGE_LIMIT = 8192, PASTE_LIMIT = 1024 * 1024 };
static gboolean sheet_range_ok(SheetView *v) {
    return (gint64)(ABS(v->x - v->ax) + 1) * (ABS(v->y - v->ay) + 1) <= RANGE_LIMIT;
}
static char *sheet_tsv(J *p, SheetView *v) {
    if (!sheet_range_ok(v)) return NULL;
    g_auto(SheetBatch) batch = {.remaining = 1048576, .pages = v->pages};
    g_autoptr(GString) out = g_string_new(NULL);
    for (int y = MIN(v->y, v->ay); y <= MAX(v->y, v->ay); y++) {
        if (y != MIN(v->y, v->ay)) g_string_append_c(out, '\n');
        for (int x = MIN(v->x, v->ax); x <= MAX(v->x, v->ax); x++) {
            int row = sheet_row(v, y);
            S(text) = cell_display_value(&batch, p, x, row, cell_style(p, x, row));
            if (batch.remaining <= 0 || strpbrk(text, "\n\r\t")) return NULL;
            if (x != MIN(v->x, v->ax)) g_string_append_c(out, '\t');
            g_string_append(out, text);
            if (out->len > PASTE_LIMIT) return NULL;
        }
    }
    return g_string_free(g_steal_pointer(&out), FALSE);
}
static gboolean sheet_paste_values(J *p, int x, int y, const char *text) {
    if (!text || strlen(text) > PASTE_LIMIT || !g_utf8_validate(text, -1, NULL)) return FALSE;
    int fields = 1;
    for (const char *q = text; *q; q++)
        if ((*q == '\t' || *q == '\n') && ++fields > RANGE_LIMIT) return FALSE;
    g_auto(GStrv) rows = g_strsplit(text, "\n", -1);
    J *cells = field(p, "cells");
    int n = json_object_object_length(cells);
    for (int pass = 0; pass < 2; pass++) {
        for (int r = 0; rows[r]; r++) {
            if (!rows[r + 1] && !*rows[r]) break;
            if (y + r >= SHEET_ROWS) return FALSE;
            size_t len = strlen(rows[r]);
            if (len && rows[r][len - 1] == '\r') rows[r][len - 1] = 0;
            g_auto(GStrv) values = g_strsplit(rows[r], "\t", -1);
            for (int c = 0; c == 0 || values[c]; c++) {
                const char *raw = values[c] ?: "";
                if (x + c >= SHEET_COLS || strlen(raw) > 1024 || strchr(raw, '\r')) return FALSE;
                char key[12];
                sheet_key(key, x + c, y + r);
                if (!pass) {
                    n += (*raw != 0) - (field(cells, key) != NULL);
                } else {
                    S(escaped) = *raw == '=' || *raw == '\'' ? F("'%s", raw) : NULL;
                    sheet_set(p, x + c, y + r, escaped ?: raw);
                }
                if (!values[0]) break;
            }
        }
        if (n > SHEET_LIMIT) return FALSE;
    }
    return TRUE;
}
typedef struct {
    GWeakRef owner;
    int serial, x, y;
    guint generation;
} SheetPaste;
static void sheet_pasted(GObject *source, GAsyncResult *res, gpointer data) {
    SheetPaste *paste = data;
    g_autoptr(GObject) owner = g_weak_ref_get(&paste->owner);
    g_weak_ref_clear(&paste->owner);
    S(text) = gdk_clipboard_read_text_finish(GDK_CLIPBOARD(source), res, NULL);
    Studio *s = owner ? g_object_get_data(owner, "studio") : NULL;
    if (s && s->d->serial == paste->serial && sheet_view(s)->generation == paste->generation) {
        remember_state(s);
        if (sheet_paste_values(s->p, paste->x, paste->y, text)) {
            sheet_refresh(s);
            studio_schedule_save(s);
        } else msg(s->d->s, "Cannot paste · use up to 8192 fields of plain tab-separated values");
    }
    g_free(paste);
}
static void sheet_clear_range(Studio *s) {
    SheetView *v = sheet_view(s);
    if (!sheet_range_ok(v)) {
        msg(s->d->s, "Select at most 8192 cells per operation");
        return;
    }
    remember_state(s);
    for (int y = MIN(v->y, v->ay); y <= MAX(v->y, v->ay); y++)
        for (int x = MIN(v->x, v->ax); x <= MAX(v->x, v->ax); x++)
            sheet_set(s->p, x, y, "");
    sheet_refresh(s);
    studio_schedule_save(s);
}
static gboolean sheet_clipboard(Studio *s, guint key) {
    SheetView *v = sheet_view(s);
    GdkClipboard *clipboard = gtk_widget_get_clipboard(s->grid);
    if (key == GDK_KEY_v) {
        SheetPaste *paste = g_new0(SheetPaste, 1);
        g_weak_ref_init(&paste->owner, s->d->root);
        paste->serial = s->d->serial;
        paste->generation = ++v->generation;
        paste->x = MIN(v->x, v->ax);
        paste->y = MIN(v->y, v->ay);
        gdk_clipboard_read_text_async(clipboard, NULL, sheet_pasted, paste);
    } else if (key == GDK_KEY_c) {
        S(text) = sheet_tsv(s->p, v);
        if (text) gdk_clipboard_set_text(clipboard, text);
        else msg(s->d->s, "Copy supports up to 8192 single-line cells and 1 MiB of values");
    } else return FALSE;
    return TRUE;
}
