// A sparse sheet has a single editor and one viewport regardless of occupied extent.
static const char *cell(J *p, int x, int y) {
    char key[12];
    sheet_key(key, x, y);
    return str(field(p, "cells"), key) ?: "";
}
static const char *cell_kind(J *p, int x, int y) {
    char key[12];
    sheet_key(key, x, y);
    const char *type = str(field(p, "cellTypes"), key);
    return type ?: (*cell(p, x, y) == '=' ? "formula" : "auto");
}
#include "formula.h"
#include "sheet_styles.h"
#include "sheet_chart.h"
static void sheet_extent(J *p, int *cols, int *rows) {
    *cols = *rows = 1;
    json_object_object_foreach(field(p, "cells"), k, v) {
        int x, y;
        if (sheet_address(k, &x, &y)) {
            *cols = MAX(*cols, x + 1);
            *rows = MAX(*rows, y + 1);
        }
    }
}
static int sheet_draw(cairo_t *c, J *pages, J *p, int w, int h, int paper, int part) {
    g_auto(SheetBatch) batch = {.remaining = 1048576, .pages = pages};
    int cols, rows;
    sheet_extent(p, &cols, &rows);
    int across = (cols + 7) / 8, left = part % across * 8, top = part / across * 20;
    int panels = across * ((rows + 19) / 20);
    if (field(p,"chart") && part == panels) {
        chart_paint(c,pages,p,w,h,paper);
        return panels + 1;
    }
    double cw = (w - 72.) / 8, ch = (h - 102.) / 21;
    color(c, inks[paper]);
    typeset(c, *str(p, "body") ? str(p, "body") : "Sheet", 0, 18, 36, 20, w - 72, TRUE);
    for (int row = -1; row < 20; row++) {
        for (int col = 0; col < 8; col++) {
            double x = 36 + col * cw, y = 65 + (row + 1) * ch;
            cairo_set_source_rgba(c, .55, .48, .5, .4);
            cairo_set_line_width(c, .6);
            cairo_rectangle(c, x, y, cw, ch);
            cairo_stroke(c);
            char heading[12];
            sheet_key(heading, left + col, -1);
            int style = row < 0 ? 0 : cell_style(p, left + col, top + row);
            cell_fill(c, style, x, y, cw, ch);
            color(c, row < 0 ? tones[paper] : inks[paper]);
            S(t) = row < 0 ? g_strdup(heading) : cell_display_value(&batch, p, left + col, top + row, style);
            cairo_save(c);
            cairo_rectangle(c, x, y, cw, ch);
            cairo_clip(c);
            typeset(c, t, 0, MIN(ch * .5, 12), x + 4, y + ch * .19, cw - 8, row < 0 || (style & SHEET_BOLD));
            cairo_restore(c);
        }
    }
    return panels + (field(p,"chart") != NULL);
}
static gboolean sheet_csv_book(J *pages, J *p, const char *path) {
    g_auto(SheetBatch) batch = {.remaining = 1048576, .pages = pages};
    int cols, rows;
    sheet_extent(p, &cols, &rows);
    if ((gint64)cols * rows > 2000000) return FALSE;
    g_autoptr(GString) t = g_string_new(NULL);
    for (int row = 0; row < rows; row++) {
        for (int col = 0; col < cols; col++) {
            S(v) = sheet_value(&batch, p, col, row);
            if (batch.remaining <= 0) return FALSE;
            if (col) g_string_append_c(t, ',');
            g_string_append_c(t, '"');
            for (char *c = v; *c; c++) {
                if (*c == '"') g_string_append_c(t, '"');
                g_string_append_c(t, *c);
            }
            g_string_append_c(t, '"');
            if (t->len > PROJECT_LIMIT) return FALSE;
        }
        g_string_append_c(t, '\n');
    }
    g_autoptr(GFile) f = g_file_new_for_path(path);
    g_autoptr(GFileOutputStream) o = g_file_create(f, G_FILE_CREATE_PRIVATE, NULL, NULL);
    return o && g_output_stream_write_all(G_OUTPUT_STREAM(o), t->str, t->len, NULL, NULL, NULL) &&
           g_output_stream_close(G_OUTPUT_STREAM(o), NULL, NULL);
}
static G_GNUC_UNUSED gboolean sheet_csv(J *p, const char *path) {
    return sheet_csv_book(NULL, p, path);
}
static void studio_schedule_save(Studio *s);
static void remember_state(Studio *s);
enum { CELL_W = 124, CELL_H = 34, ROW_LABEL = 78 };
typedef struct {
    int x, y, ax, ay;
    J *pages;
    W *address, *type, *filter, *apply;
    int matches, rows[8192];
    GtkAdjustment *left, *top;
    gboolean edited;
    guint generation;
} SheetView;
static SheetView *sheet_view(Studio *s) {
    SheetView *v = g_object_get_data(G_OBJECT(s->grid), "viewport");
    v->pages = s->pages;
    return v;
}
static int sheet_row(SheetView *v, int y) { return v->matches && y >= 0 && y < v->matches ? v->rows[y] : y; }
static void sheet_unfilter(Studio *s) {
    SheetView *v = sheet_view(s);
    if (!v->matches) return;
    v->y = v->ay = sheet_row(v, v->y);
    v->matches = 0;
    gtk_button_set_label(GTK_BUTTON(v->apply), "Filter");
    gtk_widget_set_sensitive(v->filter, TRUE);
    gtk_editable_set_editable(GTK_EDITABLE(s->formula), TRUE);
    gtk_adjustment_set_upper(v->top, SHEET_ROWS);
    gtk_adjustment_clamp_page(v->top, v->y, v->y + 1);
    msg(s->d->s, "Showing all rows");
}
static void sheet_refresh(Studio *s) {
    SheetView *v = sheet_view(s);
    gboolean loading = s->loading;
    if (loading) sheet_unfilter(s);
    int row = sheet_row(v, v->y);
    s->loading = TRUE;
    char key[12];
    sheet_key(key, v->x, row);
    gtk_editable_set_text(GTK_EDITABLE(v->address), key);
    const char *kind = cell_kind(s->p, v->x, row), *raw = cell(s->p, v->x, row);
    S(text) = EQ(kind, "text") ? F("'%s", raw) : g_strdup(raw);
    gtk_editable_set_text(GTK_EDITABLE(s->formula), text);
    gtk_label_set_text(GTK_LABEL(v->type), kind);
    v->generation++;
    v->edited = FALSE;
    gtk_widget_set_visible(s->chart,field(s->p,"chart") != NULL);
    gtk_widget_queue_draw(s->chart);
    gtk_widget_queue_draw(s->grid);
    s->loading = loading;
}
// Keep a scrolling cell visible even when an imported pane is larger than this window.
static int sheet_frozen(Studio *s, gboolean columns) {
    SheetView *v = sheet_view(s);
    if (!columns && v->matches) return 0;
    int visible = columns ? (gtk_widget_get_width(s->grid) - ROW_LABEL) / CELL_W
                          : gtk_widget_get_height(s->grid) / CELL_H - 1;
    return CLAMP(integer(s->p,columns ? "frozenCols" : "frozenRows"),0,MAX(0,visible-1));
}
static int sheet_visible_index(int slot, int offset, int frozen) {
    return slot < frozen ? slot : offset + slot;
}
static void sheet_reveal(GtkAdjustment *scroll, int index, int visible, int frozen) {
    if (index < frozen) return;
    int offset = gtk_adjustment_get_value(scroll);
    if (index < offset+frozen) gtk_adjustment_set_value(scroll,index-frozen);
    else if (index >= offset+visible) gtk_adjustment_set_value(scroll,index-visible+1);
}
static void sheet_freeze(W *w, Studio *s) {
    SheetView *v = sheet_view(s);
    if (v->matches) { msg(s->d->s,"Show all rows before freezing panes"); return; }
    remember_state(s);
    gboolean clear = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w),"clear"));
    setj(s->p,"frozenCols",json_object_new_int(clear ? 0 : v->x));
    setj(s->p,"frozenRows",json_object_new_int(clear ? 0 : v->y));
    gtk_adjustment_set_value(v->left,0);
    gtk_adjustment_set_value(v->top,0);
    gtk_widget_queue_draw(s->grid);
    studio_schedule_save(s);
}
static void sheet_select(Studio *s, int x, int y, gboolean extend) {
    SheetView *v = sheet_view(s);
    v->x = CLAMP(x, 0, SHEET_COLS - 1);
    v->y = CLAMP(y, 0, (v->matches ?: SHEET_ROWS) - 1);
    if (!extend) { v->ax = v->x; v->ay = v->y; }
    int cols = MAX(1, (gtk_widget_get_width(s->grid) - ROW_LABEL) / CELL_W);
    int rows = MAX(1, gtk_widget_get_height(s->grid) / CELL_H - 1);
    sheet_reveal(v->left,v->x,cols,sheet_frozen(s,TRUE));
    sheet_reveal(v->top,v->y,rows,sheet_frozen(s,FALSE));
    sheet_refresh(s);
}
static void sheet_resize(W *grid, int w, int h, Studio *s) {
    SheetView *v = sheet_view(s);
    gtk_adjustment_set_page_size(v->left, MAX(1, (w - ROW_LABEL) / CELL_W));
    gtk_adjustment_set_page_size(v->top, MAX(1, h / CELL_H - 1));
    if (v->matches) gtk_adjustment_set_upper(v->top, MAX(v->matches, h / CELL_H - 1));
}
static void sheet_paint(GtkDrawingArea *area, cairo_t *c, int w, int h, gpointer data) {
    Studio *s = data;
    g_auto(SheetBatch) batch = {.remaining = 262144, .pages = s->pages};
    SheetView *v = sheet_view(s);
    int left = gtk_adjustment_get_value(v->left), top = gtk_adjustment_get_value(v->top);
    int paper = integer(s->p, "paper");
    int fixed_x = sheet_frozen(s,TRUE), fixed_y = sheet_frozen(s,FALSE);
    color(c, fills[paper]);
    cairo_paint(c);
    cairo_set_line_width(c, 1);
    for (int y = -1; (y + 1) * CELL_H < h && top + y < (v->matches ?: SHEET_ROWS); y++)
        for (int x = -1; ROW_LABEL + x * CELL_W < w && left + x < SHEET_COLS; x++) {
            int col = sheet_visible_index(x,left,fixed_x);
            int visual = sheet_visible_index(y,top,fixed_y), row = sheet_row(v, visual);
            int px = x < 0 ? 0 : ROW_LABEL + x * CELL_W, py = (y + 1) * CELL_H;
            int width = x < 0 ? ROW_LABEL : CELL_W;
            gboolean header = x < 0 || y < 0;
            gboolean selected = !header && col >= MIN(v->x,v->ax) && col <= MAX(v->x,v->ax) &&
                                visual >= MIN(v->y,v->ay) && visual <= MAX(v->y,v->ay);
            cairo_save(c);
            cairo_rectangle(c, px, py, width, CELL_H);
            cairo_clip(c);
            int style = header ? 0 : cell_style(s->p, col, row);
            cell_fill(c, style, px, py, width, CELL_H);
            if (selected || header) {
                cairo_set_source_rgba(c, .42, .48, .78, selected ? .22 : .09);
                cairo_paint(c);
            }
            if ((fixed_x && x == fixed_x) || (fixed_y && y == fixed_y)) {
                color(c,tones[paper]);
                if (fixed_x && x == fixed_x) cairo_rectangle(c,px,py,2,CELL_H);
                if (fixed_y && y == fixed_y) cairo_rectangle(c,px,py,width,2);
                cairo_fill(c);
            }
            cairo_set_source_rgba(c, .5, .5, .55, .27);
            cairo_rectangle(c, px + .5, py + .5, width, CELL_H);
            cairo_stroke(c);
            color(c, header ? tones[paper] : inks[paper]);
            char key[12] = "";
            if (x >= 0 && y < 0) sheet_key(key, col, -1);
            if (y >= 0 && x < 0) g_snprintf(key, sizeof key, "%d", row + 1);
            S(text) = header ? g_strdup(key) : cell_display_value(&batch, s->p, col, row, style);
            if (*text) typeset(c, text, 0, 13, px + 8, py + 8, width - 16, header || (style & SHEET_BOLD));
            if (!header && col == v->x && visual == v->y) {
                color(c, tones[paper]);
                cairo_set_line_width(c, 2);
                cairo_rectangle(c, px + 1, py + 1, width - 2, CELL_H - 2);
                cairo_stroke(c);
            }
            cairo_restore(c);
        }
}
static void sheet_click(GtkGestureClick *click, int n, double x, double y, Studio *s) {
    if (x < ROW_LABEL || y < CELL_H) return;
    SheetView *v = sheet_view(s);
    sheet_select(s, sheet_visible_index((x-ROW_LABEL)/CELL_W,gtk_adjustment_get_value(v->left),sheet_frozen(s,TRUE)),
                 sheet_visible_index(y/CELL_H-1,gtk_adjustment_get_value(v->top),sheet_frozen(s,FALSE)),
                 gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(click)) & GDK_SHIFT_MASK);
    gtk_widget_grab_focus(n == 2 ? s->formula : s->grid);
}
static gboolean sheet_wheel(GtkEventControllerScroll *ctrl, double dx, double dy, Studio *s) {
    SheetView *v = sheet_view(s);
    if (gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(ctrl)) & GDK_SHIFT_MASK) {
        dx += dy;
        dy = 0;
    }
    gtk_adjustment_set_value(v->left, gtk_adjustment_get_value(v->left) + dx * 2);
    gtk_adjustment_set_value(v->top, gtk_adjustment_get_value(v->top) + dy * 3);
    return TRUE;
}
static void sheet_jump(W *entry, Studio *s) {
    int x, y;
    S(key) = g_ascii_strup(TXT(entry), -1);
    if (!sheet_address(key, &x, &y)) {
        msg(s->d->s, "Enter a cell address from A1 to XFD1048576");
        return;
    }
    sheet_unfilter(s);
    sheet_select(s, x, y, FALSE);
    gtk_widget_grab_focus(s->grid);
}
static const char *sheet_set(J *p, int x, int y, const char *raw) {
    char key[12];
    sheet_key(key, x, y);
    J *cells = field(p, "cells");
    if (!field(p, "cellTypes")) setj(p, "cellTypes", json_object_new_object());
    J *types = field(p, "cellTypes");
    if (!*raw) {
        json_object_object_del(cells, key);
        json_object_object_del(types, key);
        if (field(p, "cellStyles")) json_object_object_del(field(p, "cellStyles"), key);
        return "auto";
    }
    const char *kind = "text";
    if (*raw == '\'') raw++;
    else if (*raw == '=') kind = "formula";
    else if (!g_ascii_strcasecmp(raw, "TRUE") || !g_ascii_strcasecmp(raw, "FALSE")) {
        kind = "boolean";
        raw = g_ascii_toupper(*raw) == 'T' ? "TRUE" : "FALSE";
    } else {
        char *end;
        double n = g_ascii_strtod(raw, &end);
        if (end != raw && !*end && isfinite(n) && !g_ascii_isspace(*raw) &&
            !strpbrk(raw, "xX") && !(raw[0] == '0' && g_ascii_isdigit(raw[1]))) kind = "number";
    }
    setj(cells, key, js(raw));
    setj(types, key, js(kind));
    return kind;
}
static void sheet_edit(W *entry, Studio *s) {
    if (s->loading) return;
    SheetView *v = sheet_view(s);
    if (v->matches) return;
    if (strlen(TXT(entry)) > 1024 || (json_object_object_length(field(s->p,"cells")) >= SHEET_LIMIT &&
                                     !*cell(s->p, v->x, v->y))) {
        sheet_refresh(s);
        msg(s->d->s, "Cell limit reached · 1024 bytes each and 200,000 cells per sheet");
        return;
    }
    if (!v->edited) remember_state(s);
    v->generation++;
    v->edited = TRUE;
    gtk_label_set_text(GTK_LABEL(v->type), sheet_set(s->p, v->x, v->y, TXT(entry)));
    gtk_widget_queue_draw(s->grid);
    studio_schedule_save(s);
}
static void sheet_enter(W *w, Studio *s) {
    SheetView *v = sheet_view(s);
    sheet_select(s, v->x, v->y + 1, FALSE);
    gtk_widget_grab_focus(s->grid);
}
#include "ranges.h"
static void chart_select(W *w, Studio *s) {
    SheetView *v = sheet_view(s);
    int op = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w),"chart"));
    int col = MIN(v->x,v->ax), row = MIN(v->y,v->ay), count = ABS(v->y-v->ay)+1;
    if ((op==3 || op==4) && ABS(v->x-v->ax)!=1) {
        msg(s->d->s,"Select labels and one numeric column for a pie or doughnut");
        return;
    }
    if (op && (v->matches || v->x==v->ax || ABS(v->x-v->ax)>6 || count > 256)) {
        msg(s->d->s,"Select labels and 1–6 numeric columns, up to 256 rows without headers");
        return;
    }
    remember_state(s);
    if (!op) json_object_object_del(s->p,"chart");
    else {
        J *series = json_object_new_object();
        setj(series,"col",json_object_new_int(col)); setj(series,"row",json_object_new_int(row));
        setj(series,"count",json_object_new_int(count)); setj(series,"line",json_object_new_int(op==2));
        if (op>=3) setj(series,"plot",json_object_new_int(op-2));
        setj(series,"series",json_object_new_int(ABS(v->x-v->ax)));
        setj(s->p,"chart",series);
    }
    sheet_refresh(s);
    studio_schedule_save(s);
}
#include "sheet_ops.h"
static gboolean sheet_key_press(GtkEventControllerKey *ctrl, guint key, guint code, GdkModifierType mod, Studio *s) {
    SheetView *v = sheet_view(s);
    int x = v->x, y = v->y;
    if (mod & (GDK_ALT_MASK | GDK_SUPER_MASK)) return FALSE;
    if (v->matches && (key == GDK_KEY_Delete || key == GDK_KEY_BackSpace ||
                       ((mod & GDK_CONTROL_MASK) && gdk_keyval_to_lower(key) == GDK_KEY_v))) return TRUE;
    if (mod & GDK_CONTROL_MASK) return sheet_clipboard(s, gdk_keyval_to_lower(key));
    switch (key) {
    case GDK_KEY_Left: x--; break;
    case GDK_KEY_Right: x++; break;
    case GDK_KEY_Up: y--; break;
    case GDK_KEY_Down: y++; break;
    case GDK_KEY_Page_Down: y += gtk_adjustment_get_page_size(v->top); break;
    case GDK_KEY_Page_Up: y -= gtk_adjustment_get_page_size(v->top); break;
    case GDK_KEY_Home: x = 0; break;
    case GDK_KEY_Return: case GDK_KEY_F2:
        gtk_widget_grab_focus(s->formula);
        return TRUE;
    case GDK_KEY_Delete: case GDK_KEY_BackSpace:
        sheet_clear_range(s);
        return TRUE;
    default: {
        gunichar ch = gdk_keyval_to_unicode(key);
        if (v->matches || !g_unichar_isprint(ch)) return FALSE;
        char buf[8] = "";
        g_unichar_to_utf8(ch, buf);
        gtk_widget_grab_focus(s->formula);
        gtk_editable_set_text(GTK_EDITABLE(s->formula), buf);
        gtk_editable_set_position(GTK_EDITABLE(s->formula), -1);
        return TRUE;
    }}
    sheet_select(s, x, y, mod & GDK_SHIFT_MASK);
    return TRUE;
}
static void sheet_rename(W *w, Studio *s) {
    if (s->loading) return;
    const char *name = TXT(s->sheet_name);
    if (EQ(str(s->p,"body"),name)) return;
    int existing = sheet_lookup(s->pages,name);
    if (!*name || strlen(name) > 128 || strpbrk(name,"[]*/?:\\") || existing == -2 ||
        (existing >= 0 && existing != s->index) ||
        !sheet_change(s,(SheetChange){.sheet = s->index, .rename = name})) {
        msg(s->d->s,"Use a unique sheet name and check formulas before renaming");
        gtk_editable_set_text(GTK_EDITABLE(s->sheet_name),str(s->p,"body"));
        return;
    }
    sheet_refresh(s);
    studio_schedule_save(s);
}
static W *sheet_ui(Studio *s) {
    W *b = box(1, 6), *bar = box(0, 8);
    APP(b, bar);
    W *g = s->grid = gtk_drawing_area_new();
    SheetView *v = g_new0(SheetView, 1);
    g_object_set_data_full(G_OBJECT(g), "viewport", v, g_free);
    APP(bar, s->sheet_name = entry("Sheet name"));
    gtk_entry_set_max_length(GTK_ENTRY(s->sheet_name), 128);
    ON(s->sheet_name, "activate", sheet_rename, s);
    btn(bar, NULL, "Rename", sheet_rename, s);
    APP(bar, v->address = entry("A1"));
    gtk_editable_set_width_chars(GTK_EDITABLE(v->address), 10);
    gtk_editable_set_max_width_chars(GTK_EDITABLE(v->address), 10);
    gtk_widget_set_tooltip_text(v->address, "Jump to cell · A1 to XFD1048576");
    ON(v->address, "activate", sheet_jump, s);
    APP(bar, v->type = cl(label("auto"), "muted"));
    APP(bar, wide(s->formula = entry("=IF(A1>0,ROUND(A1,2),0) · prefix text with '")));
    ON(s->formula, "changed", sheet_edit, s);
    ON(s->formula, "activate", sheet_enter, s);
    W *tools = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(tools),GTK_POLICY_AUTOMATIC,GTK_POLICY_NEVER);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(tools),sheet_toolbar(s));
    APP(b, tools);
    s->chart = gtk_drawing_area_new();
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(s->chart),190);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(s->chart),chart_preview,s,NULL);
    APP(b,s->chart);
    W *row = box(0, 2);
    APP(b, grow(row));
    APP(row, wide(g));
    v->left = gtk_adjustment_new(0, 0, SHEET_COLS, 1, 8, 8);
    v->top = gtk_adjustment_new(0, 0, SHEET_ROWS, 1, 20, 20);
    APP(row, gtk_scrollbar_new(GTK_ORIENTATION_VERTICAL, v->top));
    APP(b, gtk_scrollbar_new(GTK_ORIENTATION_HORIZONTAL, v->left));
    g_signal_connect_swapped(v->top, "value-changed", G_CALLBACK(gtk_widget_queue_draw), g);
    g_signal_connect_swapped(v->left, "value-changed", G_CALLBACK(gtk_widget_queue_draw), g);
    gtk_widget_set_focusable(g, TRUE);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(g), sheet_paint, s, NULL);
    ON(g, "resize", sheet_resize, s);
    GtkGesture *click = gtk_gesture_click_new();
    ON(click, "pressed", sheet_click, s);
    gtk_widget_add_controller(g, GTK_EVENT_CONTROLLER(click));
    GtkEventController *scroll = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES);
    ON(scroll, "scroll", sheet_wheel, s);
    gtk_widget_add_controller(g, scroll);
    GtkEventController *keys = gtk_event_controller_key_new();
    ON(keys, "key-pressed", sheet_key_press, s);
    gtk_widget_add_controller(g, keys);
    return b;
}
