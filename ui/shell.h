static void panels(Shell *);
static Shell *window(void);
static void connect_panel(Shell *);
static void link_closed(GtkPopover *, Shell *);
#include "home.h"
#include "index.h"
#include "spotlight.h"
#include "reader.h"
static void panels(Shell *s) {
    reader_panels(s);
    int mask = s->zen ? 127 : s->panels;
    gtk_widget_set_visible(s->side, !s->zen && s->mode != 2);
    gtk_widget_set_visible(
        s->info, !(mask & 2) && EQ(gtk_stack_get_visible_child_name(GTK_STACK(s->stack)), "Tabs"));
    gtk_widget_set_visible(s->status, !(mask & 4));
    gtk_widget_set_visible(s->head, !(mask & 8));
    gtk_notebook_set_show_tabs(GTK_NOTEBOOK(s->tabs), !(mask & 16));
    for (int i = 0; i < gtk_notebook_get_n_pages(GTK_NOTEBOOK(s->tabs)); i++) {
        Doc *d =
            g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(s->tabs), i)), "doc");
        gtk_widget_set_visible(d->bar, !(mask & 8));
        W *z = g_object_get_data(G_OBJECT(d->bar), "zoom");
        if (z)
            gtk_widget_set_visible(z, !(mask & 8));
        reader_mask(d->strip, s->zen);
        reader_mask(d->extra, s->zen);
        reader_mask(d->editor, s->zen);
        if (d->surface)
            pad(d->surface, s->zen ? 0 : 14);
        if (d == current(s) && d->pdf && d->page)
            gtk_label_set_text(GTK_LABEL(s->folio), gtk_label_get_text(GTK_LABEL(d->page)));
    }
    num("panels", s->panels);
}
static void store_tabs(Shell *s, const char *k, gboolean shelf) {
    S(old) = get(k, "[]");
    J *a = shelf ? json_tokener_parse(old) : json_object_new_array();
    for (int i = 0; i < gtk_notebook_get_n_pages(GTK_NOTEBOOK(s->tabs)); i++) {
        Doc *d =
            g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(s->tabs), i)), "doc");
        if ((!shelf || current(s) == d) && !EQ(d->kind, "Extracted"))
            push(a, js(d->path));
    }
    put(k, encode(a));
    if (!shelf && g_str_has_prefix(k, "workspace:")) {
        S(key) = F("layout:%s", k);
        num(key, s->panels * 4 + s->mode);
    }
    json_object_put(a);
    msg(s, shelf ? "Collected • Ctrl+K → Shelf" : "Workspace saved");
}
static void load_tabs(Shell *s, const char *k, gboolean place) {
    S(data) = get(k, "[]");
    J *a = json_tokener_parse(data);
    if (!a)
        return;
    if (!len(a))
        msg(s, "No saved items");
    if (g_str_has_prefix(k, "workspace:")) {
        S(key) = F("layout:%s", k);
        int layout = pref(key, -1);
        if (layout >= 0) {
            s->panels = layout / 4;
            s->mode = layout % 4;
            sidebar(s);
            panels(s);
        }
    }
    for (size_t i = 0; i < len(a); i++) {
        const char *p = json_object_get_string(at(a, i));
        if (place)
            add_card(current(s), p, 40 + i % 3 * 230, 40 + i / 3 * 130);
        else
            open_path(s, p);
    }
    json_object_put(a);
}
static void discard(W *w, Doc *d) {
    dismiss(w);
    clear_draft(d);
    d->dirty = FALSE;
    d->pin = FALSE;
    close_doc(NULL, d);
}
#include "create/studio.h"
static void action(Shell *s, const char *a) {
    if (EQ(a, "Create")) {
        create_menu(s);
        return;
    }
    Doc *d = current(s);
    const char *file = selected(s);
    if (EQ(a, "Commands"))
        palette(s);
    else if (g_str_has_prefix(a, "Line:") && d && d->view) {
        page_view(s, "Tabs");
        GtkTextIter t;
        gtk_text_buffer_get_iter_at_line(buffer(d), &t, atoi(a + 5));
        gtk_text_buffer_place_cursor(buffer(d), &t);
        gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(d->view), &t, .15, FALSE, 0, 0);
    } else if (d && d->pdf && (EQ(a, "Find PDF") || EQ(a, "Find"))) {
        pdf_search(d);
    }

    else if (EQ(a, "Grid")) {
        num("grid", !pref("grid", 1));
        home_page(s, FALSE);
    } else if (EQ(a, "Home") || EQ(a, "Spaces"))
        page_view(s, a);
    else if (EQ(a, "Open folder"))
        choose_folder(s);
    else if (EQ(a, "Continue"))
        load_tabs(s, "session", FALSE);
    else if (EQ(a, "Location")) {
        page_view(s, "Files");
        gtk_widget_set_visible(s->address, !gtk_widget_get_visible(s->address));
        gtk_widget_grab_focus(s->address);
    } else if (EQ(a, "Tabs")) {
        if (current(s))
            page_view(s, "Tabs");
        else
            choose(s);
    } else if (EQ(a, "Sidebar")) {
        s->mode = (s->mode + 1) % 3;
        num("sidebar-mode", s->mode);
        sidebar(s);
        panels(s);
    } else if (EQ(a, "Light / dark")) {
        int previous = pref("material-theme", 0);
        num(active.dark ? "dark-preset" : "light-preset", previous);
        num("material-theme", active.dark ? pref("light-preset", 5) : pref("dark-preset", 0));
        style();
    } else if (EQ(a, "Files") || EQ(a, "Personal") || EQ(a, "File browser")) {
        if (EQ(a, "File browser") && EQ(gtk_stack_get_visible_child_name(GTK_STACK(s->stack)), "Files"))
            page_view(s, d ? "Tabs" : "Home");
        else {
            folder(s, EQ(a, "Personal") ? g_get_home_dir() : s->folder);
            page_view(s, "Files");
        }
    } else if (EQ(a, "Favorite")) {
        const char *p = d && EQ(gtk_stack_get_visible_child_name(GTK_STACK(s->stack)), "Tabs")
                            ? d->path
                            : s->folder;
        S(k) = F("favorite:%s", p);
        S(v) = get(k, NULL);
        if (v) {
            char *sql = sqlite3_mprintf("DELETE FROM state WHERE k=%Q", k);
            sqlite3_exec(db, sql, NULL, NULL, NULL);
            sqlite3_free(sql);
        } else
            put(k, p);
        recent(s);
    } else if (EQ(a, "Tools")) {
        if (d && g_path_is_absolute(d->path))
            convert(s);
        else
            palette(s);
    } else if (EQ(a, "Forward")) {
        if (s->forward) {
            folder(s, s->forward);
            page_view(s, "Files");
        }
    }

    else if (EQ(a, "Connect"))
        connect_panel(s);
    else if (EQ(a, "Open files"))
        choose(s);
    else if (EQ(a, "Grid / list"))
        toggle_file_layout(NULL, s);
    else if (EQ(a, "Compress to ZIP"))
        archive_prompt(NULL, s, "zip");
    else if (EQ(a, "Extract archive"))
        archive_prompt(NULL, s, "extract");
    else if (EQ(a, "Settings"))
        settings(s);
    else if (EQ(a, "New window"))
        window();
    else if (EQ(a, "Convert"))
        convert(s);
    else if (EQ(a, "New space") || EQ(a, "New note") || EQ(a, "Save workspace") ||
             EQ(a, "Open workspace") || EQ(a, "Rename") || EQ(a, "New folder"))
        prompt(s, a);
    else if (g_str_has_prefix(a, "Tab:")) {
        gtk_notebook_set_current_page(GTK_NOTEBOOK(s->tabs), atoi(a + 4));
        page_view(s, "Tabs");
    } else if (g_str_has_prefix(a, "Theme:")) {
        num("material-theme", atoi(a + 6));
        style();
    } else if (g_str_has_prefix(a, "Store:"))
        store_tabs(s, a + 6, FALSE);
    else if (g_str_has_prefix(a, "Workspace:")) {
        S(k) = F("workspace:%s", a + 10);
        load_tabs(s, k, FALSE);
    } else if (g_str_has_prefix(a,"CardHit:")) {
        const char *sep=strchr(a+8,':');
        gsize n=g_ascii_strtoull(a+8,NULL,10);
        if (!sep || n>strlen(sep+1)) return;
        S(id)=g_strndup(sep+1,n);
        const char *key=sep+1+n;
        if (!g_str_has_prefix(key,"Space:")) return;
        open_path(s,key);
        Doc *doc=current(s);
        Board *b=doc && EQ(doc->path,key)?doc->board:NULL;
        J *node=card_find(b,id);
        if (!node) { msg(s,"Card unavailable"); return; }
        b->z=1;
        b->x=(MAX(480,gtk_widget_get_width(b->area))-card_width(node))/2-val(node,"x");
        b->y=(MAX(360,gtk_widget_get_height(b->area))-card_height(node))/2-val(node,"y");
        board_redraw(b);
    } else if (g_str_has_prefix(a,"ProjectHit:")) {
        g_auto(GStrv) fields=g_strsplit(a+11,":",3);
        if (g_strv_length(fields)!=3 || !g_str_has_prefix(fields[2],"Project:")) return;
        open_path(s,fields[2]);
        Doc *doc=current(s);
        Studio *st=doc && EQ(doc->path,fields[2])?studio_of(doc):NULL;
        int page=atoi(fields[0]);
        if (!st || page<0 || page>=(int)len(st->pages)) return;
        st->index=page;
        studio_load(st);
        int x,y;
        if (st->kind==SHEET && sheet_address(fields[1],&x,&y)) sheet_select(st,x,y,FALSE);
        else if (g_str_has_prefix(fields[1],"layer")) {
            int layer=atoi(fields[1]+5);
            if (layer>=0 && layer<(int)len(field(st->p,"layers"))) {
                st->selected=layer;
                slide_sync_controls(st);
                gtk_widget_queue_draw(st->area);
            }
        } else if (EQ(fields[1],"notes") || EQ(fields[1],"source")) {
            W *expander=gtk_widget_get_ancestor(st->notes,GTK_TYPE_EXPANDER);
            if (expander) gtk_expander_set_expanded(GTK_EXPANDER(expander),TRUE);
            gtk_widget_grab_focus(EQ(fields[1],"source") && st->source_url?st->source_url:st->notes);
        }
    } else if (g_str_has_prefix(a, "Annotation:")) {
        const char *path = strchr(a + 11, ':') + 1;
        int page = atoi(a + 11);
        open_path(s, path);
        Doc *target = current(s);
        if (target && target->pdf && EQ(target->path, path) && target->number != page) {
            target->number = page;
            render(target);
        }
    } else if (g_str_has_prefix(a, "Match:")) {
        const char *value = strchr(a + 6, ':') + 1;
        int size = atoi(a + 6);
        S(q) = g_strndup(value, size);
        const char *path = value + size;
        open_path(s, path);
        Doc *target = current(s);
        if (target && target->pdf && EQ(target->path, path)) {
            PdfText *t = target->text;
            gtk_editable_set_text(GTK_EDITABLE(t->query), q);
            pdf_search(target);
            pdf_find(t->query, t);
        } else if (target && target->view && EQ(target->path, path)) {
            gtk_widget_show(target->extra);
            gtk_editable_set_text(GTK_EDITABLE(CHILD(target->extra)), q);
            replace_all(CHILD(target->extra), target);
        }
    } else if (g_str_has_prefix(a, "Open:"))
        open_path(s, a + 5);
    else if (EQ(a, "Collect") && d) {
        GtkTextIter start, end;
        if (d->view && gtk_text_buffer_get_selection_bounds(buffer(d), &start, &end)) {
            S(t) = gtk_text_buffer_get_text(buffer(d), &start, &end, FALSE);
            S(k) = F("Note:Selection %lld", (long long)g_get_real_time());
            put(k, t);
            S(old) = get("shelf", "[]");
            J *a = json_tokener_parse(old);
            push(a, js(k));
            put("shelf", encode(a));
            json_object_put(a);
            msg(s, "Selection saved as a linked note");
        } else
            store_tabs(s, "shelf", TRUE);
    } else if (EQ(a, "Shelf"))
        load_tabs(s, "shelf", FALSE);
    else if (EQ(a, "Place shelf") && d && d->board)
        load_tabs(s, "shelf", TRUE);
    else if (EQ(a, "Cancel jobs")) {
        cancel(s, NULL);
        msg(s, "Cancelled");
    } else if (EQ(a, "Fullscreen")) {
        if (gtk_window_is_fullscreen(GTK_WINDOW(s->win)))
            gtk_window_unfullscreen(GTK_WINDOW(s->win));
        else
            gtk_window_fullscreen(GTK_WINDOW(s->win));
    } else if (d && d->ink && EQ(a, "Annotate")) {
        palette_toggle(NULL, d->ink);
    } else if (EQ(a, "Normal") || EQ(a, "Escape")) {
        gtk_widget_hide(s->address);
        view_mode(s, NORMAL);
    } else if (EQ(a, "Zen") || EQ(a, "Pure") || EQ(a, "Focus")) {
        int mode = EQ(a, "Focus") ? FOCUS : PURE;
        view_mode(s, s->zen == mode ? NORMAL : mode);
    } else if (d && d->pdf && (EQ(a, "Previous page") || EQ(a, "Next page"))) {
        turn_page(d, EQ(a, "Previous page") ? -1 : 1);
    } else if (d && d->pic && (EQ(a, "Smaller") || EQ(a, "Larger") || EQ(a, "Fit page"))) {
        zoom_step(d, EQ(a, "Smaller") ? -1 : EQ(a, "Larger") ? 1 : 0);
    } else if (EQ(a, "Up")) {
        S(p) = g_path_get_dirname(s->folder);
        folder(s, p);
    } else if (EQ(a, "Back")) {
        g_free(s->forward);
        s->forward = g_strdup(s->folder);
        folder(s, s->previous ? s->previous : s->folder);
        page_view(s, "Files");
    }

    else if (EQ(a, "Hidden files")) {
        s->hidden = !s->hidden;
        folder(s, s->folder);
    } else if (EQ(a, "Reopen")) {
        S(p) = get("closed", NULL);
        open_path(s, p);
    } else if ((EQ(a, "Copy") || EQ(a, "Cut")) && file) {
        stage_files(s, EQ(a, "Cut"));
    } else if (EQ(a, "Paste"))
        start_batch(s, g_object_get_data(G_OBJECT(s->files), "clipboard"), s->folder, s->cut);
    else if (EQ(a, "Trash selected") && file)
        confirm_trash(s);
    else if (d && EQ(a, "Save"))
        save(d);
    else if (d && EQ(a, "Discard changes") && d->dirty) {
        W *b = dialog(s, "Discard unsaved edits?", 350, 100);
        cl(btn(b, NULL, "Discard and close", discard, d), "destructive-action");
    } else if (d && EQ(a, "Close"))
        close_doc(NULL, d);
    else if (d && EQ(a, "Find") && d->extra)
        search_toggle(NULL, d);
    else if (d && EQ(a, "Duplicate tab")) {
        S(p) = g_strdup(d->path);
        open_path(s, p);
    } else if (d && EQ(a, "Pin / unpin")) {
        d->pin = !d->pin;
        msg(s, d->pin ? "Tab pinned" : "Tab unpinned");
    } else if (d && EQ(a, "Copy path"))
        gdk_clipboard_set_text(gtk_widget_get_clipboard(s->win), d->path);
    else if (d && (EQ(a, "Reveal") || EQ(a, "External"))) {
        S(p) = EQ(a, "Reveal") ? g_path_get_dirname(d->path) : g_strdup(d->path);
        if (!g_path_is_absolute(p))
            return;
        g_autoptr(GFile) f = g_file_new_for_path(p);
        g_autoptr(GtkFileLauncher) l = gtk_file_launcher_new(f);
        gtk_file_launcher_set_always_ask(l, EQ(a, "External"));
        gtk_file_launcher_launch(l, GTK_WINDOW(s->win), NULL, NULL, NULL);
    } else {
        const char *keys[] = {"Sidebar", "Inspector",    "Status bar", "Toolbar",
                              "Tab bar", "File browser", NULL};
        for (int i = 0; keys[i]; i++)
            if (EQ(a, keys[i])) {
                s->panels ^= 1 << i;
                panels(s);
                return;
            }
        msg(s, "Select a compatible item first");
    }
}
static gboolean keys(GtkEventControllerKey *c, guint k, guint code, GdkModifierType m, Shell *s) {
    if (quick_key(s, k, m))
        return TRUE;
    Studio *studio = studio_of(current(s));
    if ((!studio || !studio->present) && reader_keys(s, k, m))
        return TRUE;
    if (studio && EQ(gtk_stack_get_visible_child_name(GTK_STACK(s->stack)), "Tabs")) {
        if (studio->present) {
            if (k == GDK_KEY_Escape || k == GDK_KEY_F9)
                toggle_present(NULL, studio);
            else if (k == GDK_KEY_Left || k == GDK_KEY_Right || k == GDK_KEY_space)
                step_page(studio, k == GDK_KEY_Left ? -1 : 1);
            return TRUE;
        }
        if (m & GDK_CONTROL_MASK) {
            if (k == GDK_KEY_s) {
                studio_save(studio);
                if (!studio->d->dirty)
                    msg(s, "Saved locally");
                return TRUE;
            }
            if (k == GDK_KEY_e) {
                studio_export(NULL, studio);
                return TRUE;
            }
            if (studio->kind != SHEET && (k == GDK_KEY_b || k == GDK_KEY_i || k == GDK_KEY_u)) {
                format_selection(studio, k == GDK_KEY_b ? "**" : k == GDK_KEY_i ? "//" : "__");
                return TRUE;
            }
        }
    }
    const char *a = NULL;
    if (m & GDK_CONTROL_MASK) {
        switch (gdk_keyval_to_lower(k)) {
        case GDK_KEY_c:
        case GDK_KEY_x:
        case GDK_KEY_v: {
            W *f = gtk_window_get_focus(GTK_WINDOW(s->win));
            if (EQ(gtk_stack_get_visible_child_name(GTK_STACK(s->stack)), "Files") &&
                (!f || (!GTK_IS_EDITABLE(f) && !gtk_widget_is_ancestor(f, s->filter))))
                a = gdk_keyval_to_lower(k) == GDK_KEY_c ? "Copy" :
                    gdk_keyval_to_lower(k) == GDK_KEY_x ? "Cut" : "Paste";
            break;
        }
        case GDK_KEY_Tab:
        case GDK_KEY_ISO_Left_Tab: {
            GtkNotebook *n = GTK_NOTEBOOK(s->tabs);
            int count = gtk_notebook_get_n_pages(n);
            if (count) {
                gtk_notebook_set_current_page(
                    n,
                    (gtk_notebook_get_current_page(n) + (m & GDK_SHIFT_MASK ? -1 : 1) + count) % count);
                page_view(s, "Tabs");
            }
            return TRUE;
        }
        case GDK_KEY_l:
            a = "Location";
            break;
        case GDK_KEY_k:
            a = "Commands";
            break;
        case GDK_KEY_j:
            a = "Collect";
            break;
        case GDK_KEY_s:
            a = "Save";
            break;
        case GDK_KEY_o:
            a = "Open files";
            break;
        case GDK_KEY_w:
            a = "Close";
            break;
        case GDK_KEY_n:
            a = m & GDK_SHIFT_MASK ? "New window" : "Create";
            break;
        case GDK_KEY_f:
            a = "Find";
            break;
        case GDK_KEY_comma:
            a = "Settings";
            break;
        case GDK_KEY_e:
            if (m & GDK_SHIFT_MASK)
                a = "Convert";
            break;
        case GDK_KEY_Escape:
            a = "Cancel jobs";
            break;
        }
    } else
        switch (k) {
        case GDK_KEY_F2:
            a = "Status bar";
            break;
        case GDK_KEY_F3:
            a = "Toolbar";
            break;
        case GDK_KEY_F4:
            a = "Tab bar";
            break;
        case GDK_KEY_F6:
            a = "Sidebar";
            break;
        case GDK_KEY_F7:
            a = "File browser";
            break;
        case GDK_KEY_F8:
            a = "Inspector";
            break;
        case GDK_KEY_F9:
            a = "Zen";
            break;
        case GDK_KEY_F11:
            a = "Fullscreen";
            break;
        case GDK_KEY_Escape:
            a = "Escape";
            break;
        case GDK_KEY_space: {
            W *focus = gtk_window_get_focus(GTK_WINDOW(s->win));
            if (focus && (gtk_widget_is_ancestor(focus, s->files) ||
                          (s->filegrid && gtk_widget_is_ancestor(focus, s->filegrid))) && selected(s)) {
                quick_start(NULL, s);
                return TRUE;
            }
            break;
        }
        }
    if (a) {
        action(s, a);
        return TRUE;
    }
    return FALSE;
}
static gboolean closing(W *w, Shell *s) {
    GtkNotebook *n = GTK_NOTEBOOK(s->tabs);
    for (int i = 0; i < gtk_notebook_get_n_pages(n); i++) {
        Doc *d = g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(n, i)), "doc");
        flow_flush(d);
        if (d->dirty) {
            gtk_notebook_set_current_page(n, i);
            msg(s, "Unsaved changes • Ctrl+S to save or Ctrl+K → Discard changes");
            return TRUE;
        }
    }
    if (current(s) && pref("history", 1))
        store_tabs(s, "session", FALSE);
    cancel(s, NULL);
    return FALSE;
}
static void switched(GtkNotebook *n, W *w, guint index, Shell *s) {
    Doc *d = current(s);
    if (d && d->media)
        gtk_media_stream_pause(gtk_video_get_media_stream(GTK_VIDEO(d->media)));
}
static void switched_after(GtkNotebook *n, W *w, guint index, Shell *s) {
    inspect(s);
    panels(s);
}
static void on_pop(W *w, Shell *s) {
    if (!gtk_popover_get_child(GTK_POPOVER(w)))
        connect_panel(s);
}
static Shell *window(void) {
    Shell *s = g_new0(Shell, 1);
    s->dropstart = -1;
    W *w = s->win = cl(gtk_application_window_new(app), "prism");
    gtk_window_set_title(GTK_WINDOW(w), "PRISM");
    gtk_window_set_default_size(GTK_WINDOW(w), 1110, 728);
    W *h = s->head = gtk_header_bar_new();
    gtk_window_set_titlebar(GTK_WINDOW(w), h);
#define left(w) gtk_header_bar_pack_start(GTK_HEADER_BAR(h), w)
#define right(w) gtk_header_bar_pack_end(GTK_HEADER_BAR(h), w)
    gtk_window_set_icon_name(GTK_WINDOW(w), "io.prism.Workspace");
    W *brand = btn(NULL, NULL, "About PRISM", about_prism, s);
    W *lockup = box(0, 7);
    APP(lockup, brand_mark(28));
    APP(lockup, title("PRISM", "brand"));
    gtk_button_set_child(GTK_BUTTON(brand), lockup);
    left(brand);
    left(cmd(NULL, s, "sidebar-show-symbolic", "Cycle sidebar   F6", "Sidebar"));
    W *history = cl(box(0, 0), "button-group");
    cmd(history, s, "go-previous-symbolic", "Previous folder", "Back");
    cmd(history, s, "go-next-symbolic", "Next folder", "Forward");
    left(history);
    W *spot = cmd(NULL, s, NULL, "Spotlight   Ctrl+K", "Commands");
    gtk_widget_remove_css_class(spot, "flat");
    cl(spot, "searchpill");
    W *q = box(0, 10);
    APP(q, icon("edit-find-symbolic"));
    APP(q, wide(label("Search PRISM")));
    APP(q, title("Ctrl K", "keycap"));
    gtk_widget_set_hexpand(spot, FALSE);
    gtk_button_set_child(GTK_BUTTON(spot), q);
    gtk_widget_set_size_request(spot, 255, -1);
    gtk_header_bar_set_title_widget(GTK_HEADER_BAR(h), spot);
    W *views = cl(box(0, 0), "button-group");
    cmd(views, s, "view-paged-symbolic", "Focus mode", "Focus");
    cmd(views, s, "view-reveal-symbolic", "PRISM Pure • F9", "Pure");
    right(views);
    right(cmd(NULL, s, "emblem-system-symbolic", "Settings", "Settings"));
    right(cmd(NULL, s, "display-brightness-symbolic", "Toggle light and dark", "Light / dark"));
    s->link = gtk_menu_button_new();
    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(s->link), "network-transmit-receive-symbolic");
    gtk_menu_button_set_has_frame(GTK_MENU_BUTTON(s->link), FALSE);
    gtk_widget_set_tooltip_text(s->link, "Connect • offline");
    right(s->link);
    s->pop = gtk_popover_new();
    cl(s->pop, "network");
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(s->link), s->pop);
    ON(s->pop, "closed", link_closed, s);
    ON(s->pop, "show", on_pop, s);
    W *b = box(1, 0);
    reader_controls(s, b);
    W *split = s->split = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    APP(b, grow(split));
    W *side = s->side = cl(box(1, 7), "side");
    gtk_paned_set_start_child(GTK_PANED(split), side);
    gtk_paned_set_resize_start_child(GTK_PANED(split), FALSE);
    gtk_paned_set_shrink_start_child(GTK_PANED(split), FALSE);
    APP(side, nav_container(s));
    W *sections = s->sections = box(1, 5);
    W *library = scroll(sections);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(library), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    APP(side, library);
    APP(sections, cl(gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), "spacer"));
    W *fav = gtk_expander_new("Favorites");
    gtk_expander_set_expanded(GTK_EXPANDER(fav), TRUE);
    APP(sections, pad(fav, 5));
    s->recent = box(1, 2);
    gtk_expander_set_child(GTK_EXPANDER(fav), s->recent);
    W *places = gtk_expander_new("Locations");
    gtk_expander_set_expanded(GTK_EXPANDER(places), TRUE);
    APP(sections, pad(places, 5));
    W *loc = box(1, 0);
    gtk_expander_set_child(GTK_EXPANDER(places), loc);
    line_button(loc, s, "user-home-symbolic", "Personal", "Personal", "nav");
    for (int i = 0; i < 3; i++) {
        const char *p = g_get_user_special_dir((GUserDirectory[]){
            G_USER_DIRECTORY_DOWNLOAD, G_USER_DIRECTORY_DOCUMENTS, G_USER_DIRECTORY_PICTURES}[i]);
        if (!p)
            continue;
        S(n) = g_path_get_basename(p);
        S(a) = F("Open:%s", p);
        line_button(loc, s,
                    (const char *[]){"folder-download-symbolic", "folder-documents-symbolic",
                                     "folder-pictures-symbolic"}[i],
                    n, a, "nav");
    }

    s->foot = box(1, 2);
    APP(side, s->foot);
    line_button(s->foot, s, "list-add-symbolic", "Create", "Create", "banner-action");
    line_button(s->foot, s, "folder-download-symbolic", "Shelf", "Shelf", "nav");
    W *r = box(0, 2);
    gtk_paned_set_end_child(GTK_PANED(split), r);
    s->stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(s->stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_stack_set_transition_duration(GTK_STACK(s->stack), pref("motion", 1) ? CLAMP(pref("speed", 160), 0, 300) : 0);
    APP(r, wide(pad(s->stack, 4)));
    gtk_stack_set_hhomogeneous(GTK_STACK(s->stack), FALSE);
    gtk_stack_set_vhomogeneous(GTK_STACK(s->stack), FALSE);
    s->home = pad(box(1, 16), 21);
    W *home = scroll(s->home);
    gtk_stack_add_named(GTK_STACK(s->stack), home, "Home");
    s->tabs = cl(gtk_notebook_new(), "workspace-tabs");
    gtk_notebook_set_scrollable(GTK_NOTEBOOK(s->tabs), TRUE);
    gtk_stack_add_named(GTK_STACK(s->stack), tab_surface(s->tabs), "Tabs");
    W *t = s->tools = box(1, 8);
    gtk_stack_add_named(GTK_STACK(s->stack), t, "Files");
    W *row = cl(box(0, 4), "bar");
    APP(t, row);
    cmd(row, s, "go-up-symbolic", "Parent", "Up");
    APP(row, wide(s->crumb = box(0, 4)));
    cmd(row, s, "list-add-symbolic", "Create", "Create");
    cmd(row, s, "document-edit-symbolic", "Location   Ctrl+L", "Location");
    cmd(row, s, "folder-new-symbolic", "New folder", "New folder");
    cmd(row, s, "starred-symbolic", "Pin folder", "Favorite");
    cmd(row, s, "view-more-symbolic", "File actions", "Commands");
    s->address = entry("Location");
    APP(t, s->address);
    gtk_widget_hide(s->address);
    ON(s->address, "activate", address, s);
    s->filter = gtk_search_entry_new();
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(s->filter), "Filter this folder");
    APP(t, s->filter);
    ON(s->filter, "search-changed", filter_change, s);
    make_browser(s);
    APP(t, cl(scroll(s->fileview), "glass"));
    s->info = pad(box(1, 10), 14);
    gtk_widget_set_hexpand(s->info, FALSE);
    gtk_widget_set_size_request(s->info, 175, -1);
    APP(r, s->info);
    s->status = cl(label(""), "status");
    APP(b, s->status);
    s->panels = pref("panels", 2) & ~33;
    s->mode = pref("sidebar-mode", 0);
    sidebar(s);
    ON(split, "notify::position", set_width, s);
    panels(s);
    recent(s);
    s->folder = g_strdup(g_get_home_dir());
    location_update(s);
    ON(s->tabs, "switch-page", switched, s);
    g_signal_connect_after(s->tabs, "switch-page", G_CALLBACK(switched_after), s);
    GtkEventController *c = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(c, GTK_PHASE_CAPTURE);
    ON(c, "key-pressed", keys, s);
    gtk_widget_add_controller(w, c);
    GtkDropTarget *drop = gtk_drop_target_new(GDK_TYPE_FILE_LIST, GDK_ACTION_COPY);
    ON(drop, "drop", drop_files, s);
    gtk_widget_add_controller(s->stack, GTK_EVENT_CONTROLLER(drop));
    ON(w, "close-request", closing, s);
    g_object_set_data(G_OBJECT(w), "shell", s);
    gtk_window_present(GTK_WINDOW(w));
    return s;
}
static int launch(GApplication *a, GApplicationCommandLine *cmdline, gpointer data) {
    if (!css) {
        css = gtk_css_provider_new();
        gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css),
                                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
        style();
    }
    int argc;
    g_auto(GStrv) v = g_application_command_line_get_arguments(cmdline, &argc);
    GtkWindow *active = gtk_application_get_active_window(app);
    Shell *s = active ? g_object_get_data(G_OBJECT(active), "shell") : NULL;
    if (!s || argc == 1 || EQ(v[1], "--new-window"))
        s = window();
    for (int i = 1; i < argc; i++) {
        if (EQ(v[i], "--new-window"))
            continue;
        if (EQ(v[i], "--workspace") && i + 1 < argc) {
            S(k) = F("workspace:%s", v[++i]);
            load_tabs(s, k, FALSE);
            continue;
        }
        g_autoptr(GFile) f = g_application_command_line_create_file_for_arg(cmdline, v[i]);
        S(p) = g_file_get_path(f);
        open_path(s, p);
    }
    int start = pref("startup", pref("restore", 0));
    if (argc == 1 && start == 1 && pref("history", 1))
        load_tabs(s, "session", FALSE);
    if (argc == 1 && start == 2) {
        S(p) = get("last-folder", g_get_home_dir());
        folder(s, p);
        page_view(s, "Files");
    } else if (argc == 1 && start == 3)
        page_view(s, "Tabs");
    else if (!current(s) && !EQ(gtk_stack_get_visible_child_name(GTK_STACK(s->stack)), "Files"))
        page_view(s, "Home");
    gtk_window_present(GTK_WINDOW(s->win));
    return 0;
}
int desktop(int argc, char **argv) {
    umask(0077);
    exe = g_strdup(argv[0]);
    temp = g_dir_make_tmp("prism-XXXXXX", NULL);
    S(dir) = g_build_filename(g_get_user_data_dir(), "prism", NULL);
    S(path) = g_build_filename(dir, "workspace.sqlite", NULL);
    if (!temp || g_mkdir_with_parents(dir, 0700) || sqlite3_open(path, &db) != SQLITE_OK)
        return 1;
    sqlite3_busy_timeout(db, 1200);
    if (sqlite3_exec(db,
                     "CREATE TABLE IF NOT EXISTS state(k TEXT PRIMARY KEY,v TEXT,t INTEGER);PRAGMA "
                     "user_version=1",
                     NULL, NULL, NULL))
        return 1;
    if (!project_recovery_init()) return 1;
    g_set_application_name("PRISM");
    app = gtk_application_new("io.prism.Workspace", G_APPLICATION_HANDLES_COMMAND_LINE);
    ON(app, "command-line", launch, NULL);
    int code = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    sqlite3_close(db);
    GDir *d = g_dir_open(temp, 0, NULL);
    if (d) {
        const char *n;
        while ((n = g_dir_read_name(d))) {
            S(p) = g_build_filename(temp, n, NULL);
            g_unlink(p);
        }
        g_dir_close(d);
    }
    g_rmdir(temp);
    return code;
}
