// Only the active transition owns snapshots. Tick handlers never retain the editor or project.
typedef struct {
    cairo_surface_t *before, *after, *objects;
    guint tick;
    gint64 start, duration;
    double progress, width, height;
    int transition, entrance, direction;
} SlideMotion;

static void slide_motion_free(gpointer data) {
    SlideMotion *m = data;
    if (m->before)
        cairo_surface_destroy(m->before);
    if (m->after)
        cairo_surface_destroy(m->after);
    if (m->objects)
        cairo_surface_destroy(m->objects);
    g_free(m);
}
static void slide_stop(W *area) {
    SlideMotion *m = g_object_get_data(G_OBJECT(area), "slide-motion");
    if (m) {
        gtk_widget_remove_tick_callback(area, m->tick);
        g_object_set_data(G_OBJECT(area), "slide-motion", NULL);
        gtk_widget_queue_draw(area);
    }
}
static double slide_ease(double t) {
    t = CLAMP(t, 0., 1.);
    return t * t * (3. - 2. * t);
}
static void slide_paint(cairo_t *c, cairo_surface_t *image, double x, double y, double opacity) {
    cairo_set_source_surface(c, image, x, y);
    cairo_pattern_set_extend(cairo_get_source(c), CAIRO_EXTEND_PAD);
    cairo_paint_with_alpha(c, opacity);
}
static void slide_frame_draw(cairo_t *c, SlideMotion *m) {
    double w = m->width, h = m->height;
    double t = m->transition ? slide_ease(m->progress / (m->objects ? .65 : 1.)) : 1.;
    cairo_save(c);
    cairo_rectangle(c, 0, 0, w, h);
    cairo_clip(c);
    if (t < 1.)
        slide_paint(c, m->before, m->transition == 2 ? -w * t * m->direction : 0, 0, 1.);
    if (m->transition == 2 || m->transition == 3) {
        double edge = m->direction > 0 ? w * (1. - t) : 0;
        cairo_rectangle(c, edge, 0, t * w, h);
        cairo_clip(c);
        if (m->transition == 2)
            cairo_translate(c, (1. - t) * w * m->direction, 0);
    } else if (m->transition == 4) {
        double z = 1. + (1. - t) * .11;
        cairo_translate(c, w * (1. - z) / 2., h * (1. - z) / 2.);
        cairo_scale(c, z, z);
    }
    slide_paint(c, m->after, 0, 0, m->transition == 1 || m->transition == 4 ? t : 1.);
    if (m->objects) {
        double start = m->transition ? .52 : 0;
        double phase = slide_ease((m->progress - start) / (1. - start));
        double rise = m->entrance == 2 ? h * .09 * (1. - phase) : 0;
        cairo_set_source_surface(c, m->objects, 0, rise);
        cairo_paint_with_alpha(c, phase);
    }
    cairo_restore(c);
}
static gboolean slide_tick(W *area, GdkFrameClock *clock, gpointer data) {
    SlideMotion *m = data;
    gint64 now = gdk_frame_clock_get_frame_time(clock);
    if (!m->start)
        m->start = now;
    m->progress = (now - m->start) / (double)m->duration;
    gtk_widget_queue_draw(area);
    if (m->progress < 1.)
        return G_SOURCE_CONTINUE;
    g_object_set_data(G_OBJECT(area), "slide-motion", NULL);
    return G_SOURCE_REMOVE;
}
static cairo_surface_t *slide_bitmap(SlideMotion *m, double scale) {
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32,
        ceil(m->width * scale), ceil(m->height * scale));
    cairo_surface_set_device_scale(surface, scale, scale);
    return surface;
}
static int slide_choice(J *p, const char *key, int max) {
    return ordinal(p, key, max) ? integer(p, key) : 0;
}
static gint64 slide_duration(gboolean enabled, int speed, gboolean combined) {
    return enabled ? (gint64)CLAMP(speed, 0, 300) * (combined ? 3300 : 2200) : 0;
}
static void slide_start(Studio *s, int from, int from_part, int direction) {
    if (s->kind != SLIDES)
        return;
    int transition = slide_choice(s->p, "transition", 4);
    int entrance = !s->part && len(field(s->p, "layers")) ? slide_choice(s->p, "entrance", 2) : 0;
    gboolean animations = TRUE;
    g_object_get(gtk_widget_get_settings(s->area), "gtk-enable-animations", &animations, NULL);
    gint64 duration = slide_duration(animations && pref("motion", 1), pref("speed", 160), transition && entrance);
    if ((!transition && !entrance) || !duration || !gtk_widget_get_mapped(s->area)) {
        slide_stop(s->area);
        return;
    }
    int layout = integer(s->root, "layout");
    SlideMotion *m = g_new0(SlideMotion, 1);
    *m = (SlideMotion){.width = sizes[layout][0], .height = sizes[layout][1],
                       .duration = duration, .direction = direction, .transition = transition, .entrance = entrance};
    // At most two megapixels per surface, including on HiDPI monitors.
    double scale = MIN(sqrt(2000000. / (m->width * m->height)),
                       CLAMP(s->scale * gtk_widget_get_scale_factor(s->area), 1., 2.));
    SlideMotion *active = g_object_get_data(G_OBJECT(s->area), "slide-motion");
    if (transition) {
        m->before = slide_bitmap(m, scale);
        cairo_t *c = cairo_create(m->before);
        if (active && active->width == m->width && active->height == m->height)
            slide_frame_draw(c, active);
        else if (from >= 0 && from < (int)len(s->pages))
            draw_page(c, s->root, from, from_part, -1);
        else {
            cairo_set_source_rgb(c, .06, .06, .08);
            cairo_paint(c);
        }
        cairo_destroy(c);
    }
    slide_stop(s->area);
    m->after = slide_bitmap(m, scale);
    cairo_t *c = cairo_create(m->after);
    s->parts = draw_page(c, s->root, s->index, s->part, entrance ? SLIDE_BACKGROUND : -1);
    cairo_destroy(c);
    if (entrance) {
        m->objects = slide_bitmap(m, scale);
        c = cairo_create(m->objects);
        paint_layers(c, s->p, integer(s->p, "paper"), -1);
        cairo_destroy(c);
    }
    if ((m->before && cairo_surface_status(m->before)) || cairo_surface_status(m->after) ||
        (m->objects && cairo_surface_status(m->objects))) {
        slide_motion_free(m);
        return;
    }
    g_object_set_data_full(G_OBJECT(s->area), "slide-motion", m, slide_motion_free);
    m->tick = gtk_widget_add_tick_callback(s->area, slide_tick, m, NULL);
}
static void slide_preview(W *w, Studio *s) {
    slide_start(s, s->index - 1, 0, 1);
    if (!g_object_get_data(G_OBJECT(s->area), "slide-motion"))
        msg(s->d->s, "Enable motion and choose a transition or an effect for slide objects");
}
