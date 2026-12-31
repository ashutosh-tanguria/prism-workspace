// Notebook retains scrolling, keyboard focus, close buttons and drag reordering.
// The non-targetable highlight follows the actual tab labels after allocation.
typedef struct {
    GtkNotebook *book;
    double left, right, from_left, from_right;
    gint64 start;
    guint tick;
    int duration;
    gboolean valid;
} TabMotion;

static gboolean tab_target(TabMotion *m, W *area, graphene_rect_t *bounds) {
    if (!gtk_notebook_get_show_tabs(m->book)) return FALSE;
    W *page = gtk_notebook_get_nth_page(m->book, gtk_notebook_get_current_page(m->book));
    W *label = page ? gtk_notebook_get_tab_label(m->book, page) : NULL;
    return label && gtk_widget_get_mapped(label) &&
           gtk_widget_compute_bounds(label, area, bounds) && bounds->size.width > 0;
}
static gboolean tab_frame(W *area, GdkFrameClock *clock, gpointer data) {
    TabMotion *m = data;
    graphene_rect_t r;
    if (!tab_target(m, area, &r)) {
        m->tick = 0;
        m->valid = FALSE;
        gtk_widget_queue_draw(area);
        return G_SOURCE_REMOVE;
    }
    gint64 now = gdk_frame_clock_get_frame_time(clock);
    if (!m->start) m->start = now;
    double t = (now - m->start) / (1000. * m->duration);
    prism_motion_edges(m->from_left, m->from_right, r.origin.x, r.origin.x + r.size.width,
                       t, &m->left, &m->right);
    gtk_widget_queue_draw(area);
    if (t < 1) return G_SOURCE_CONTINUE;
    m->tick = 0;
    return G_SOURCE_REMOVE;
}
static void tab_highlight(GtkDrawingArea *area, cairo_t *c, int w, int h, gpointer data) {
    TabMotion *m = data;
    graphene_rect_t r;
    if (!tab_target(m, GTK_WIDGET(area), &r)) { m->valid = FALSE; return; }
    if (!m->tick) {
        m->left = r.origin.x;
        m->right = r.origin.x + r.size.width;
    }
    m->valid = TRUE;
    GdkRGBA color;
    gtk_widget_get_color(GTK_WIDGET(area), &color);
    double y = MIN(h - 2., ceil(r.origin.y + r.size.height) + 2.);
    cairo_set_line_cap(c, CAIRO_LINE_CAP_ROUND);
    cairo_move_to(c, m->left, y);
    cairo_line_to(c, m->right, y);
    cairo_set_source_rgba(c, color.red, color.green, color.blue, .18);
    cairo_set_line_width(c, 5);
    cairo_stroke_preserve(c);
    cairo_set_line_width(c, 2);
    gdk_cairo_set_source_rgba(c, &color);
    cairo_stroke(c);
}
static void tab_retarget(GtkNotebook *book, W *page, guint pos, W *area) {
    TabMotion *m = g_object_get_data(G_OBJECT(area), "tab-motion");
    if (m->tick) { gtk_widget_remove_tick_callback(area, m->tick); m->tick = 0; }
    m->duration = shell_motion_duration();
    if (m->valid && m->duration && gtk_widget_get_mapped(area)) {
        m->from_left = m->left;
        m->from_right = m->right;
        m->start = 0;
        m->tick = gtk_widget_add_tick_callback(area, tab_frame, m, NULL);
    }
    gtk_widget_queue_draw(area);
}
static W *tab_surface(W *book) {
    W *overlay = gtk_overlay_new(), *area = cl(gtk_drawing_area_new(), "tab-light");
    gtk_overlay_set_child(GTK_OVERLAY(overlay), book);
    gtk_widget_set_can_target(area, FALSE);
    gtk_widget_set_valign(area, GTK_ALIGN_START);
    gtk_widget_set_size_request(area, -1, 50);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), area);
    TabMotion *m = g_new0(TabMotion, 1);
    m->book = GTK_NOTEBOOK(book);
    g_object_set_data_full(G_OBJECT(area), "tab-motion", m, g_free);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(area), tab_highlight, m, NULL);
    g_signal_connect_object(book, "switch-page", G_CALLBACK(tab_retarget), area, G_CONNECT_AFTER);
    g_signal_connect_object(book, "page-reordered", G_CALLBACK(tab_retarget), area, G_CONNECT_AFTER);
    g_signal_connect_object(book, "page-removed", G_CALLBACK(tab_retarget), area, G_CONNECT_AFTER);
    g_signal_connect_object(book, "notify::show-tabs", G_CALLBACK(gtk_widget_queue_draw), area, G_CONNECT_SWAPPED);
    return overlay;
}
