// Focus keeps the navigation island. Pure reveals it only on demand.
enum { NORMAL, PURE, FOCUS };
static void panels(Shell *);
static void view_mode(Shell *s, int mode) {
    if (mode && !current(s)) {
        msg(s, "Open a tab first");
        return;
    }
    if (mode)
        page_view(s, "Tabs");
    s->previous_mode = mode && s->zen != mode ? s->zen : NORMAL;
    s->zen = mode;
    s->nav_key = FALSE;
    panels(s);
}
static void reader_move(GtkEventControllerMotion *c, double x, double y, Shell *s) {
    if (s->zen != PURE || s->quick || s->nav_key)
        return;
    if (y < 7)
        gtk_widget_show(s->island);
    else if (y > gtk_widget_get_height(s->island) + 32)
        gtk_widget_hide(s->island);
}
static void reader_panels(Shell *s) {
    Doc *d = current(s);
    pad(s->stack, s->zen ? 0 : 6);
    gtk_widget_set_visible(s->island, s->zen == FOCUS);
    gtk_widget_set_visible(s->reader_pages, d && d->pdf);
    gtk_widget_set_visible(s->reader_zoom, d && d->pic);
    gtk_widget_set_visible(s->reader_find, d && (d->pdf || d->view));
    if (s->zen)
        cl(s->win, "immersive");
    else
        gtk_widget_remove_css_class(s->win, "immersive");
}
static void reader_controls(Shell *s, W *content) {
    W *o = gtk_overlay_new();
    gtk_window_set_child(GTK_WINDOW(s->win), o);
    gtk_overlay_set_child(GTK_OVERLAY(o), content);
    W *b = s->island = cl(pad(box(0, 2), 10), "float");
    gtk_widget_set_halign(b, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(b, GTK_ALIGN_START);
    gtk_overlay_add_overlay(GTK_OVERLAY(o), b);
    cmd(b, s, "view-restore-symbolic", "Restore workspace • Esc", "Normal");
    cmd(b, s, "view-reveal-symbolic", "Pure • F9", "Pure");
    W *r = s->reader_pages = box(0, 1);
    APP(b, r);
    cmd(r, s, "go-previous-symbolic", "Previous page • Page Up", "Previous page");
    s->folio = label("");
    APP(r, s->folio);
    cmd(r, s, "go-next-symbolic", "Next page • Page Down", "Next page");
    r = s->reader_zoom = box(0, 1);
    APP(b, r);
    cmd(r, s, "zoom-out-symbolic", "Zoom out", "Smaller");
    cmd(r, s, "zoom-fit-best-symbolic", "Fit page", "Fit page");
    cmd(r, s, "zoom-in-symbolic", "Zoom in", "Larger");
    cmd(s->reader_zoom, s, "document-edit-symbolic", "Annotate • Ctrl+Shift+A", "Annotate");
    reader_options(s->reader_zoom, s, TRUE);
    s->reader_find = cmd(b, s, "edit-find-symbolic", "Search • Ctrl+F", "Find");
    cmd(b, s, "view-fullscreen-symbolic", "Fullscreen • F11", "Fullscreen");
    GtkEventController *c = gtk_event_controller_motion_new();
    gtk_event_controller_set_propagation_phase(c, GTK_PHASE_CAPTURE);
    ON(c, "motion", reader_move, s);
    gtk_widget_add_controller(o, c);
}
static void reader_mask(W *w, gboolean hide) {
    if (!w)
        return;
    if (hide && !g_object_get_data(G_OBJECT(w), "saved-visibility")) {
        g_object_set_data(G_OBJECT(w), "saved-visibility",
                          GINT_TO_POINTER(1 + gtk_widget_get_visible(w)));
        gtk_widget_hide(w);
    } else if (!hide) {
        int saved = GPOINTER_TO_INT(g_object_steal_data(G_OBJECT(w), "saved-visibility"));
        if (saved)
            gtk_widget_set_visible(w, saved == 2);
    }
}
static gboolean reader_keys(Shell *s, guint k, GdkModifierType m) {
    Doc *d = current(s);
    if (s->quick)
        return FALSE;
    PdfText *t = d ? d->text : NULL;
    if (t && t->first >= 0 && gtk_widget_get_visible(t->actions) && (m & GDK_CONTROL_MASK) &&
        k == GDK_KEY_c) {
        pdf_apply(CHILD(t->actions), t);
        return TRUE;
    }
    if (k == GDK_KEY_Escape) {
        if (t && gtk_widget_get_visible(t->actions)) {
            pdf_clear(t);
            return TRUE;
        }
        if (t && gtk_widget_get_visible(t->search)) {
            pdf_close(NULL, t);
            return TRUE;
        }
        if (d && d->ink && gtk_widget_get_visible(((Ink *)d->ink)->palette)) {
            palette_toggle(NULL, d->ink);
            return TRUE;
        }
        if (d && d->extra && gtk_widget_get_visible(d->extra)) {
            gtk_widget_hide(d->extra);
            return TRUE;
        }
        if (s->zen == PURE && gtk_widget_get_visible(s->island)) {
            s->nav_key = FALSE;
            gtk_widget_hide(s->island);
            return TRUE;
        }
        if (s->zen) {
            int previous = s->previous_mode;
            view_mode(s, previous);
            s->previous_mode = NORMAL;
            return TRUE;
        }
        if (gtk_window_is_fullscreen(GTK_WINDOW(s->win))) {
            gtk_window_unfullscreen(GTK_WINDOW(s->win));
            return TRUE;
        }
    }
    if (!d || !EQ(gtk_stack_get_visible_child_name(GTK_STACK(s->stack)), "Tabs"))
        return FALSE;
    if ((m & (GDK_CONTROL_MASK | GDK_SHIFT_MASK)) == (GDK_CONTROL_MASK | GDK_SHIFT_MASK)) {
        guint key = gdk_keyval_to_lower(k);
        if (d->ink && key == GDK_KEY_a) {
            palette_toggle(NULL, d->ink);
            return TRUE;
        }
        if (key == (pref("alternate-reader-keys", 0) ? GDK_KEY_y : GDK_KEY_z)) {
            action(s, "Pure");
            return TRUE;
        }
        if (key == (pref("alternate-reader-keys", 0) ? GDK_KEY_g : GDK_KEY_f)) {
            action(s, "Focus");
            return TRUE;
        }
    }
    if (k == GDK_KEY_F10 && s->zen) {
        s->nav_key = TRUE;
        gtk_widget_show(s->island);
        gtk_widget_grab_focus(CHILD(s->island));
        return TRUE;
    }
    if (d->pic && (m & GDK_CONTROL_MASK) &&
        (k == GDK_KEY_equal || k == GDK_KEY_plus || k == GDK_KEY_minus || k == GDK_KEY_0)) {
        zoom_step(d, k == GDK_KEY_minus ? -1 : k == GDK_KEY_0 ? 0 : 1);
        return TRUE;
    }
    if (d->pdf && (k == GDK_KEY_Page_Up || k == GDK_KEY_Page_Down)) {
        action(s, k == GDK_KEY_Page_Up ? "Previous page" : "Next page");
        return TRUE;
    }
    return FALSE;
}
