// World coordinates include negative positions and ink outside a card's origin.
typedef struct { double x, y, right, bottom; } BoardRect;
static BoardRect board_bounds_of(J *n) {
    double x = val(n, "x"), y = val(n, "y");
    J *ink = field(n, "prismInk");
    if (!ink)
        return (BoardRect){x, y, x + card_width(n), y + card_height(n)};
    double r = val(n, "marker") ? 8 : 1.5;
    BoardRect rect = {x - r, y - r, x + r, y + r};
    if (field(n, "minX"))
        return (BoardRect){rect.x + val(n,"minX"), rect.y + val(n,"minY"),
                           rect.right + val(n,"maxX"), rect.bottom + val(n,"maxY")};
    // Older strokes did not cache extents.
    for (size_t j = 0; j + 1 < len(ink); j += 2) {
        double px = x + json_object_get_double(at(ink, j));
        double py = y + json_object_get_double(at(ink, j + 1));
        rect.x = MIN(rect.x, px - r);
        rect.y = MIN(rect.y, py - r);
        rect.right = MAX(rect.right, px + r);
        rect.bottom = MAX(rect.bottom, py + r);
    }
    return rect;
}
static BoardRect board_bounds(Board *b) {
    BoardRect all = {G_MAXDOUBLE, G_MAXDOUBLE, -G_MAXDOUBLE, -G_MAXDOUBLE};
    for (size_t i = 0; i < len(b->nodes); i++) {
        BoardRect r = board_bounds_of(at(b->nodes, i));
        all.x = MIN(all.x, r.x);
        all.y = MIN(all.y, r.y);
        all.right = MAX(all.right, r.right);
        all.bottom = MAX(all.bottom, r.bottom);
    }
    return all;
}
static void board_fit(Board *b, int width, int height) {
    if (!len(b->nodes) || width < 1 || height < 1) {
        b->x = b->y = 0;
        b->z = 1;
        return;
    }
    BoardRect r = board_bounds(b);
    b->z = CLAMP(MIN(width / MAX(1., r.right - r.x), height / MAX(1., r.bottom - r.y)), .001, 1.5);
    b->x = (width / 2. + 24) / b->z - (r.x + r.right) / 2.;
    b->y = (height / 2. + 24) / b->z - (r.y + r.bottom) / 2.;
}
static BoardMap board_projection(Board *b, double w, double h, double vw, double vh) {
    BoardRect r = board_bounds(b);
    r.x = MIN(r.x, -b->x);
    r.y = MIN(r.y, -b->y);
    r.right = MAX(r.right, vw / b->z - b->x);
    r.bottom = MAX(r.bottom, vh / b->z - b->y);
    double s = MIN((w - 16) / MAX(1., r.right - r.x), (h - 16) / MAX(1., r.bottom - r.y));
    return (BoardMap){(w - (r.x + r.right) * s) / 2., (h - (r.y + r.bottom) * s) / 2., s};
}
static void board_map_draw(GtkDrawingArea *area, cairo_t *c, int w, int h, gpointer data) {
    Board *b = data;
    if (w < 20 || h < 20) return;
    int vw = gtk_widget_get_width(b->area), vh = gtk_widget_get_height(b->area);
    BoardMap m = b->projection = board_projection(b, w, h, vw, vh);
    rounded(c, 0, 0, w, h);
    cairo_clip(c);
    if (b->dark) cairo_set_source_rgb(c, .12, .09, .14);
    else cairo_set_source_rgb(c, .96, .93, .92);
    cairo_paint(c);
    for (size_t i = 0; i < len(b->nodes); i++) {
        J *n = at(b->nodes, i);
        BoardRect r = board_bounds_of(n);
        if (field(n, "prismInk")) cairo_set_source_rgba(c, .95, .45, .32, .52);
        else if (field(n, "file")) cairo_set_source_rgba(c, .46, .46, .88, .8);
        else cairo_set_source_rgba(c, .83, .47, .58, .82);
        cairo_rectangle(c, m.x + r.x * m.s, m.y + r.y * m.s,
                        MAX(1., (r.right - r.x) * m.s), MAX(1., (r.bottom - r.y) * m.s));
        cairo_fill(c);
    }
    cairo_rectangle(c, m.x - b->x * m.s, m.y - b->y * m.s,
                    MAX(2., vw / b->z * m.s), MAX(2., vh / b->z * m.s));
    cairo_set_source_rgba(c, .65, .36, .49, .12);
    cairo_fill_preserve(c);
    if (b->dark) cairo_set_source_rgb(c, 1, .84, .78);
    else cairo_set_source_rgb(c, .42, .1, .22);
    cairo_set_line_width(c, 1.4);
    cairo_stroke(c);
}
static void board_map_center(Board *b, double x, double y, int vw, int vh) {
    BoardMap m = b->projection;
    if (!(m.s > 0)) return;
    b->x = vw / (2. * b->z) - (x - m.x) / m.s;
    b->y = vh / (2. * b->z) - (y - m.y) / m.s;
}
static void board_map_click(GtkGestureClick *gesture, int count, double x, double y, Board *b) {
    board_map_center(b, x, y, gtk_widget_get_width(b->area), gtk_widget_get_height(b->area));
    board_redraw(b);
}
static void board_map_toggle(W *w, Board *b) {
    gtk_widget_set_visible(b->map, !gtk_widget_get_visible(b->map));
}
static void board_map_resize(GtkDrawingArea *area, int w, int h, Board *b) {
    gtk_widget_queue_draw(b->map);
}
static gboolean board_grip(Board *b, J *n, double x, double y) {
    double dx = (val(n, "x") + card_width(n) + b->x) * b->z - x;
    double dy = (val(n, "y") + card_height(n) + b->y) * b->z - y;
    return b->z >= .28 && dx >= 0 && dy >= 0 &&
           dx <= MIN(22., card_width(n) * b->z / 3) && dy <= MIN(22., card_height(n) * b->z / 3);
}
static void board_card_resize(Board *b, double dx, double dy) {
    setj(b->item, "width", jd(CLAMP(b->ox + dx, 120., 2000.)));
    setj(b->item, "height", jd(CLAMP(b->oy + dy, 100., 2000.)));
}
static void board_hover(GtkEventControllerMotion *motion, double x, double y, Board *b) {
    if (b->item) return;
    J *n = hit(b, x, y);
    gboolean grip = n && board_grip(b, n, x, y) &&
        !gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->pen)) &&
        !gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->marker)) &&
        !gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->eraser)) &&
        !gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->connect));
    gtk_widget_set_cursor_from_name(b->area, grip ? "se-resize" : NULL);
}
