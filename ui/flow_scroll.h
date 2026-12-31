// Touchpad deltas already arrive at device cadence. Smooth discrete wheel
// notches only, retaining the remaining distance across rapid input.
static void flow_stop_scroll(Flow *f) {
    if (!f->tick) return;
    gtk_widget_remove_tick_callback(f->area, f->tick);
    f->tick = 0;
}
static gboolean flow_tick(W *area, GdkFrameClock *clock, gpointer data) {
    Flow *f = data;
    gint64 now = gdk_frame_clock_get_frame_time(clock);
    double dt = CLAMP((now - f->last_tick) / 1e6, .001, .1);
    f->last_tick = now;
    double dy = f->target_y - f->y, dx = f->target_pan - f->pan;
    gboolean done = fabs(dy) + fabs(dx) < .6;
    double amount = done ? 1. : -expm1(-dt * 27.);
    flow_move(f, f->y + amount * dy, f->pan + amount * dx);
    if (!done) return G_SOURCE_CONTINUE;
    f->tick = 0;
    flow_schedule(f);
    return G_SOURCE_REMOVE;
}
static void flow_scroll_by(Flow *f, double dy, double dx, gboolean discrete) {
    gboolean animate = FALSE;
    if (discrete)
        g_object_get(gtk_widget_get_settings(f->area), "gtk-enable-animations", &animate, NULL);
    if (!animate || !f->offsets) {
        flow_stop_scroll(f);
        flow_move(f, f->y + dy, f->pan + dx);
        return;
    }
    if (!f->tick) {
        f->target_y = f->y;
        f->target_pan = f->pan;
        f->last_tick = g_get_monotonic_time();
        f->tick = gtk_widget_add_tick_callback(f->area, flow_tick, f, NULL);
    }
    if ((f->target_y - f->y) * dy < 0) f->target_y = f->y;
    if ((f->target_pan - f->pan) * dx < 0) f->target_pan = f->pan;
    double limit = MAX(0., f->width * (f->d->zoom - 1.) / 2);
    f->target_y = CLAMP(f->target_y + dy, 0., MAX(0., f->offsets[f->rows] - f->height));
    f->target_pan = CLAMP(f->target_pan + dx, -limit, limit);
}
static void flow_unmap(W *area, Flow *f) { flow_stop_scroll(f); }
