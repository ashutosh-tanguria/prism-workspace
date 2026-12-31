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
// File arrows follow a naturally sorted gallery in the current file's directory.
// The initial tab and pinned tabs are retained; transient gallery tabs are replaced.
static gboolean reader_file_type(const char *name, gboolean images) {
    S(low) = g_ascii_strdown(name, -1);
    return images ? g_regex_match_simple("\\.(png|jpe?g|webp|gif|bmp|tiff?|svg|ico|avif|heic)$", low, 0, 0)
                  : g_regex_match_simple("\\.(pdf|pptx?|docx?|xlsx?|od[pts]|rtf)$", low, 0, 0);
}
static gint gallery_compare(gconstpointer a, gconstpointer b) {
    const char *x = *(char *const *)a, *y = *(char *const *)b;
    S(kx) = g_utf8_collate_key_for_filename(x, -1);
    S(ky) = g_utf8_collate_key_for_filename(y, -1);
    return strcmp(kx, ky);
}
static gboolean gallery_step(Doc *d, int dir) {
    if (!d || !d->pic || !g_path_is_absolute(d->path)) return FALSE;
    gboolean images = EQ(d->kind, "Image");
    S(folder_path) = g_path_get_dirname(d->path);
    S(name) = g_path_get_basename(d->path);
    GDir *folder = g_dir_open(folder_path, 0, NULL);
    if (!folder) return FALSE;
    GPtrArray *items = g_ptr_array_new_with_free_func(g_free);
    const char *file;
    int scanned = 0;
    while ((file = g_dir_read_name(folder)) && scanned++ < 10000) {
        if (!g_utf8_validate(file, -1, NULL) || !reader_file_type(file, images)) continue;
        if (file[0] == '.' && name[0] != '.') continue;
        S(path) = g_build_filename(folder_path, file, NULL);
        if (g_file_test(path, G_FILE_TEST_IS_REGULAR)) g_ptr_array_add(items, g_strdup(file));
    }
    g_dir_close(folder);
    g_ptr_array_sort(items, gallery_compare);
    S(next) = NULL;
    for (int i = 0; i < (int)items->len; i++) {
        if (EQ(name, g_ptr_array_index(items, i)) && i + dir >= 0 && i + dir < (int)items->len) {
            next = g_build_filename(folder_path, g_ptr_array_index(items, i + dir), NULL);
            break;
        }
    }
    g_ptr_array_unref(items);
    if (!next) { msg(d->s, dir < 0 ? "First file in gallery" : "Last file in gallery"); return TRUE; }
    Shell *s = d->s;
    GtkNotebook *tabs = GTK_NOTEBOOK(s->tabs);
    gboolean reused = FALSE;
    for (int i = 0; i < gtk_notebook_get_n_pages(tabs); i++) {
        Doc *other = g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(tabs, i)), "doc");
        if (other && EQ(other->path, next)) { gtk_notebook_set_current_page(tabs, i); reused = TRUE; break; }
    }
    if (!reused) {
        open_path(s, next);
        Doc *active = current(s);
        if (active && active != d) active->gallery = TRUE;
    }
    Doc *active = current(s);
    if (active && active != d) {
        if (d->gallery && !d->pin && !d->dirty) close_doc(NULL, d);
        Flow *f = active->flow;
        if (f && f->columns) gtk_widget_grab_focus(f->area);
        else if (active->scroll) gtk_widget_grab_focus(active->scroll);
    }
    return TRUE;
}
static gboolean reader_navigation_focus(Shell *s, Doc *d) {
    W *focus = gtk_window_get_focus(GTK_WINDOW(s->win));
    for (W *w = focus; w; w = gtk_widget_get_parent(w)) {
        if (GTK_IS_EDITABLE(w) || GTK_IS_TEXT_VIEW(w) || GTK_IS_DROP_DOWN(w) ||
            GTK_IS_RANGE(w) || GTK_IS_LIST_VIEW(w) || GTK_IS_POPOVER(w)) return FALSE;
        if (w == d->root) break;
    }
    if (focus && focus != d->root && !gtk_widget_is_ancestor(focus, d->root)) return FALSE;
    if (d->ink && gtk_widget_get_visible(((Ink *)d->ink)->palette)) return FALSE;
    return TRUE;
}
static void reader_present(W *button, Shell *s) {
    Doc *d = current(s);
    Flow *f = d ? d->flow : NULL;
    if (!f || !d->pdf || !d->count || !d->original) return;
    W *pop = button ? gtk_widget_get_ancestor(button, GTK_TYPE_POPOVER) : NULL;
    if (pop) gtk_popover_popdown(GTK_POPOVER(pop));
    if (f->presenting) {
        f->presenting = FALSE;
        d->fit_width = f->old_fit;
        d->zoom = f->old_zoom;
        if (!f->old_fullscreen) gtk_window_unfullscreen(GTK_WINDOW(s->win));
        view_mode(s, f->old_mode);
        gtk_widget_set_visible(f->rail, f->old_columns != 0);
        flow_switch(d, f->old_columns);
        return;
    }
    f->old_mode = s->zen;
    f->old_fullscreen = gtk_window_is_fullscreen(GTK_WINDOW(s->win));
    f->old_columns = f->columns;
    f->old_zoom = d->zoom;
    f->old_fit = d->fit_width;
    f->presenting = TRUE;
    d->fit_width = FALSE;
    d->zoom = 1;
    PdfText *t = d->text;
    if (t) pdf_close(NULL, t);
    view_mode(s, PURE);
    flow_switch(d, 1);
    gtk_widget_hide(f->rail);
    gtk_revealer_set_reveal_child(GTK_REVEALER(f->dock), FALSE);
    gtk_window_fullscreen(GTK_WINDOW(s->win));
}
static gboolean reader_keys(Shell *s, guint k, GdkModifierType m) {
    Doc *d = current(s);
    if (s->quick)
        return FALSE;
    PdfText *t = d ? d->text : NULL;
    Flow *flow = d ? d->flow : NULL;
    if (d && d->pdf && k == GDK_KEY_F5 && !(m & (GDK_ALT_MASK | GDK_CONTROL_MASK))) {
        reader_present(NULL, s);
        return TRUE;
    }
    if (d && d->pdf && k == GDK_KEY_d && (m & GDK_CONTROL_MASK) && reader_navigation_focus(s, d)) {
        bookmark_toggle(d, d->number);
        return TRUE;
    }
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
        if (flow && flow->presenting) {
            reader_present(NULL, s);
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
    if (d->pic && reader_navigation_focus(s, d) && !(m & GDK_ALT_MASK) &&
        (k == GDK_KEY_equal || k == GDK_KEY_plus || k == GDK_KEY_minus ||
         ((m & GDK_CONTROL_MASK) && k == GDK_KEY_0))) {
        zoom_step(d, k == GDK_KEY_minus ? -1 : k == GDK_KEY_0 ? 0 : 1);
        return TRUE;
    }
    if (!(m & (GDK_CONTROL_MASK | GDK_ALT_MASK | GDK_SHIFT_MASK)) && reader_navigation_focus(s, d)) {
        if (flow && flow->columns && (k == GDK_KEY_Home || k == GDK_KEY_End)) {
            flow_jump(flow, k == GDK_KEY_Home ? 1 : d->count);
            return TRUE;
        }
        if (flow && flow->presenting && (k == GDK_KEY_Left || k == GDK_KEY_Right ||
                                       k == GDK_KEY_space || k == GDK_KEY_BackSpace)) {
            turn_page(d, k == GDK_KEY_Left || k == GDK_KEY_BackSpace ? -1 : 1);
            return TRUE;
        }
        if (flow && flow->columns && !flow->presenting && (k == GDK_KEY_Up || k == GDK_KEY_Down || k == GDK_KEY_space)) {
            flow_scroll_by(flow, k == GDK_KEY_space ? flow->height * .88 : k == GDK_KEY_Up ? -64 : 64, 0, TRUE);
            return TRUE;
        }
        if (d->pdf && (k == GDK_KEY_Page_Up || k == GDK_KEY_Page_Down || k == GDK_KEY_Up || k == GDK_KEY_Down)) {
            turn_page(d, k == GDK_KEY_Page_Up || k == GDK_KEY_Up ? -1 : 1);
            return TRUE;
        }
        if (d->pic && (k == GDK_KEY_Left || k == GDK_KEY_Right))
            return gallery_step(d, k == GDK_KEY_Left ? -1 : 1);
    }
    return FALSE;
}
