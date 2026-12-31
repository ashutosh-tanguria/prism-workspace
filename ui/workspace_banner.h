// Vector glass facets stay sharp at any scale. The left edge remains clear
// for the title and shortcuts even in narrow windows.
static void prism_facets(GtkDrawingArea *area, cairo_t *c, int w, int h, gpointer data) {
    if (w < 470 || h < 36) return;
    GdkRGBA accent;
    gtk_widget_get_color(GTK_WIDGET(area), &accent);
    double size = MIN(h, (w - 280.) * .47);
    cairo_translate(c, w - 1.16 * size, h / 2.);
    cairo_scale(c, size, size);
    cairo_pattern_t *halo = cairo_pattern_create_radial(0, 0, 0, 0, 0, 1.3);
    cairo_pattern_add_color_stop_rgba(halo, 0, accent.red, accent.green, accent.blue, .38);
    cairo_pattern_add_color_stop_rgba(halo, 1, accent.red, accent.green, accent.blue, 0);
    cairo_set_source(c, halo);
    cairo_paint(c);
    cairo_pattern_destroy(halo);
    const double colors[][3] = {{.52,.82,1.}, {.76,.64,1.}, {1.,.63,.81}, {1.,.73,.51}};
    for (int i = 0; i < 4; i++) {
        const double *v = colors[i];
        cairo_move_to(c, .15, -.01);
        cairo_line_to(c, 1.2, -.44 + .22 * i);
        cairo_line_to(c, 1.2, -.32 + .22 * i);
        cairo_close_path(c);
        cairo_set_source_rgba(c, v[0], v[1], v[2], .34);
        cairo_fill(c);
    }
    cairo_pattern_t *beam = cairo_pattern_create_linear(-1.65, 0, -.2, 0);
    cairo_pattern_add_color_stop_rgba(beam, 0, 1, 1, 1, 0);
    cairo_pattern_add_color_stop_rgba(beam, 1, 1, 1, 1, .89);
    cairo_set_source(c, beam);
    cairo_move_to(c, -1.65, .19);
    cairo_line_to(c, -.15, -.03);
    cairo_set_line_width(c, .014);
    cairo_stroke(c);
    cairo_pattern_destroy(beam);
    const double points[][2] = {{-.03,-.39}, {-.45,.28}, {.3,.32}, {.46,.11}, {.1,-.32}, {-.09,.04}};
    const int face[][3] = {{0,1,5}, {1,2,5}, {2,0,5}, {0,2,3}, {0,3,4}};
    for (int i=0; i<5; i++) {
        const double *v = colors[i%4];
        const double *a=points[face[i][0]], *b=points[face[i][1]], *d=points[face[i][2]];
        cairo_move_to(c, a[0], a[1]); cairo_line_to(c, b[0], b[1]);
        cairo_line_to(c, d[0], d[1]); cairo_close_path(c);
        cairo_pattern_t *p=cairo_pattern_create_linear(a[0],a[1],b[0],b[1]);
        cairo_pattern_add_color_stop_rgba(p,0,1,1,1,.86);
        cairo_pattern_add_color_stop_rgba(p,.39,v[0],v[1],v[2],.66);
        cairo_pattern_add_color_stop_rgba(p,1,accent.red,accent.green,accent.blue,.18);
        cairo_set_source(c,p); cairo_fill_preserve(c); cairo_pattern_destroy(p);
        cairo_set_line_width(c,.006);
        cairo_set_source_rgba(c,1,1,1,.65); cairo_stroke(c);
    }
}
static W *workspace_banner(Shell *s, gboolean spaces) {
    W *overlay = cl(gtk_overlay_new(), "workspace-banner");
    gtk_widget_set_overflow(overlay, GTK_OVERFLOW_HIDDEN);
    W *art = cl(gtk_drawing_area_new(), "facets");
    gtk_overlay_set_child(GTK_OVERLAY(overlay), art);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(art), prism_facets, NULL, NULL);
    W *content = pad(box(1, 9), 22);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), content);
    gtk_overlay_set_measure_overlay(GTK_OVERLAY(overlay), content, TRUE);
    g_autoptr(GDateTime) now = g_date_time_new_now_local();
    S(date) = g_date_time_format(now, "%A, %e %B");
    APP(content, title(date, "today"));
    APP(content, title(spaces ? "Spaces" : "My workspace", "headline"));
    W *tools = box(0, 7);
    gtk_widget_set_halign(tools, GTK_ALIGN_START);
    APP(content, tools);
    line_button(tools, s, "list-add-symbolic", "Create", "Create", "banner-action");
    if (!spaces && gtk_notebook_get_n_pages(GTK_NOTEBOOK(s->tabs)))
        line_button(tools, s, "go-next-symbolic", "Open tabs", "Tabs", "banner-link");
    else
        line_button(tools, s, "edit-find-symbolic", "Spotlight", "Commands", "banner-link");
    return overlay;
}
