static W *title(const char *t, const char *c) {
    W *l = gtk_label_new(t);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    return cl(l, c);
}
static W *icon(const char *i) { return gtk_image_new_from_icon_name(i); }
static const char *symbol(const char *p) {
    if (g_str_has_prefix(p, "Space:"))
        return "view-grid-symbolic";
    if (g_str_has_prefix(p, "Note:"))
        return "document-edit-symbolic";
    S(m) = g_content_type_guess(p, NULL, 0, NULL);
    if (g_str_has_prefix(m, "image/"))
        return "image-x-generic-symbolic";
    if (g_str_has_prefix(m, "video/"))
        return "video-x-generic-symbolic";
    if (g_str_has_prefix(m, "audio/"))
        return "audio-x-generic-symbolic";
    if (EQ(m, "application/pdf"))
        return "x-office-document-symbolic";
    return "text-x-generic-symbolic";
}
static W *line_button(W *b, Shell *s, const char *i, const char *t, const char *a, const char *klass) {
    W *w = cl(cmd(b, s, NULL, t, a), klass);
    W *r = box(0, 12);
    APP(r, icon(i));
    if (t && *t)
        APP(r, wide(label(t)));
    gtk_button_set_child(GTK_BUTTON(w), r);
    return w;
}
static void page_view(Shell *s, const char *id);
static void recent(Shell *s) {
    clear(s->recent);
    sqlite3_stmt *q = NULL;
    sqlite3_prepare_v2(db, "SELECT v FROM state WHERE k LIKE 'favorite:%' ORDER BY rowid DESC LIMIT 8",
                       -1, &q, NULL);
    while (sqlite3_step(q) == SQLITE_ROW) {
        const char *v = (const char *)sqlite3_column_text(q, 0);
        S(n) = g_path_get_basename(v);
        S(a) = F("Open:%s", v);
        line_button(s->recent, s, g_file_test(v, G_FILE_TEST_IS_DIR) ? "folder-symbolic" : symbol(v), n,
                    a, "nav");
    }
    sqlite3_finalize(q);
    if (!CHILD(s->recent))
        line_button(s->recent, s, "star-new-symbolic", "Pin current", "Favorite", "nav");
}
static void folder_response(GtkNativeDialog *n, int response, Shell *s) {
    if (response == GTK_RESPONSE_ACCEPT) {
        g_autoptr(GFile) f = gtk_file_chooser_get_file(GTK_FILE_CHOOSER(n));
        S(p) = g_file_get_path(f);
        if (p) {
            folder(s, p);
            page_view(s, "Files");
        }
    }
    g_object_unref(n);
}
static void choose_folder(Shell *s) {
    GtkFileChooserNative *n = gtk_file_chooser_native_new(
        "Open folder", GTK_WINDOW(s->win), GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER, "Open", "Cancel");
    ON(n, "response", folder_response, s);
    gtk_native_dialog_show(GTK_NATIVE_DIALOG(n));
}
static void thumbnail_done(Doc *d, const char *path) {
    W *pic = d->pic;
    gtk_picture_set_filename(GTK_PICTURE(pic), path);
    g_unlink(path);
}
static void home_thumbnail(Shell *s, W *b, const char *p, const char *a, const char *n) {
    W *w = cl(cmd(b, s, NULL, n, a), "preview-card"), *v = box(1, 6);
    gtk_button_set_child(GTK_BUTTON(w), v);
    W *frame = cl(box(0, 0), "thumb");
    gtk_widget_set_overflow(frame, GTK_OVERFLOW_HIDDEN);
    gtk_widget_set_size_request(frame, -1, 113);
    gtk_widget_set_vexpand(frame, FALSE);
    APP(v, frame);
    W *text = box(0, 7);
    APP(v, pad(text, 4));
    APP(text, icon(symbol(p)));
    APP(text, cl(wide(label(n)), "filetitle"));
    S(m) = g_content_type_guess(p, NULL, 0, NULL);
    gboolean pdf = EQ(m, "application/pdf");
    if (pdf || g_str_has_prefix(m, "image/")) {
        Doc *d = g_new0(Doc, 1);
        d->s = s;
        d->serial = ++sequence;
        d->root = frame;
        d->pic = gtk_picture_new();
        gtk_picture_set_content_fit(GTK_PICTURE(d->pic), pdf ? GTK_CONTENT_FIT_CONTAIN : GTK_CONTENT_FIT_COVER);
        // An overlay keeps the source image's natural size out of row measurement.
        W *viewport = gtk_overlay_new();
        gtk_overlay_add_overlay(GTK_OVERLAY(viewport), d->pic);
        APP(frame, wide(viewport));
        g_object_set_data_full(G_OBJECT(frame), "doc", d, free_doc);
        S(out) = scratch("png");
        job(s, d, pdf ? "mini" : "thumbnail", out, (char *[]){(char *)p, NULL}, thumbnail_done);
    } else {
        char buf[300] = {0};
        FILE *f = fopen(p, "rb");
        if (f) {
            size_t n = fread(buf, 1, 299, f);
            buf[n] = 0;
            fclose(f);
        }
        S(clean) = g_utf8_make_valid(buf, -1);
        W *preview = cl(label(clean), "mini");
        gtk_label_set_lines(GTK_LABEL(preview), 5);
        gtk_label_set_wrap(GTK_LABEL(preview), TRUE);
        gtk_label_set_wrap_mode(GTK_LABEL(preview), PANGO_WRAP_CHAR);
        gtk_label_set_yalign(GTK_LABEL(preview), 0);
        APP(frame, pad(wide(preview), 12));
    }
}
#include "workspace_banner.h"
static void home_page(Shell *s, gboolean spaces) {
    W *b = s->home;
    clear(b);
    APP(b, workspace_banner(s, spaces));
    W *actions = box(0, 10);
    APP(b, actions);
    gtk_box_set_homogeneous(GTK_BOX(actions), TRUE);
    if (!spaces) {
        cl(line_button(actions, s, "document-open-symbolic", "Open file", "Open files", "hero"),
           "primary");
        cl(line_button(actions, s, "folder-open-symbolic", "Open folder", "Open folder", "hero"),
           "glass");
    } else
        cl(line_button(actions, s, "document-edit-symbolic", "New note", "New note", "hero"), "glass");
    cl(line_button(actions, s, "view-grid-symbolic", "New space", "New space", "hero"), "glass");
    sqlite3_stmt *q = NULL;
    sqlite3_prepare_v2(db,
                       spaces
                           ? "SELECT k FROM state WHERE k LIKE 'Project:%' OR k LIKE 'Space:%' OR k "
                             "LIKE 'Note:%' OR k LIKE "
                             "'workspace:%' ORDER BY rowid DESC LIMIT 60"
                           : "SELECT v FROM state WHERE k LIKE 'recent:%' ORDER BY rowid DESC LIMIT 14",
                       -1, &q, NULL);
    W *list = cl(box(1, 1), "listset"), *tiles = box(0, 12);
    gtk_box_set_homogeneous(GTK_BOX(tiles), TRUE);
    int count = 0, thumbs = 0;
    while (sqlite3_step(q) == SQLITE_ROW && (spaces || pref("history", 1))) {
        const char *p = (const char *)sqlite3_column_text(q, 0);
        gboolean file = g_path_is_absolute(p);
        GStatBuf st;
        if (file && (g_lstat(p, &st) || !S_ISREG(st.st_mode)))
            continue;
        if (!count++) {
            W *h = box(0, 8);
            APP(b, h);
            APP(h, wide(title(spaces ? "Library" : "Recent files", "title")));
            if (!spaces)
                cmd(h, s, pref("grid", 1) ? "view-list-symbolic" : "view-grid-symbolic",
                    "Switch recent view", "Grid");
            cmd(h, s, "edit-find-symbolic", "Spotlight", "Commands");
            APP(b, tiles);
            APP(b, cl(list, "glass"));
        }
        S(n) = file ? g_path_get_basename(p) : g_strdup(strchr(p, ':') ? strchr(p, ':') + 1 : p);
        S(a) = g_str_has_prefix(p, "workspace:") ? F("Workspace:%s", p + 10) : F("Open:%s", p);
        if (!spaces && file && thumbs < 3 && pref("grid", 1)) {
            S(type) = g_content_type_guess(p, NULL, 0, NULL);
            if (g_str_has_prefix(type, "image/") || g_str_has_prefix(type, "text/") ||
                EQ(type, "application/pdf")) {
                home_thumbnail(s, tiles, p, a, n);
                thumbs++;
                continue;
            }
        }
        W *w = cmd(list, s, NULL, n, a);
        cl(w, "home-row");
        W *row = box(0, 14);
        gtk_button_set_child(GTK_BUTTON(w), row);
        APP(row, cl(icon(symbol(p)), "filemark"));
        W *text = wide(box(1, 2));
        APP(row, text);
        APP(text, cl(label(n), "filetitle"));
        S(dir) = file ? g_path_get_dirname(p) : NULL;
        S(location) = dir ? g_path_get_basename(dir) : g_strndup(p, strcspn(p, ":"));
        APP(text, cl(label(location), "mini"));
        if (file) {
            S(size) = g_format_size(st.st_size);
            APP(row, title(size, "mini"));
            g_autoptr(GDateTime) date = g_date_time_new_from_unix_local(st.st_mtime);
            S(t) = g_date_time_format(date, "%d %b");
            APP(row, title(t, "muted"));
        }
        APP(row, cl(icon("go-next-symbolic"), "muted"));
    }
    sqlite3_finalize(q);
    if (count) {
        gtk_widget_set_visible(tiles, thumbs > 0);
        gtk_widget_set_visible(list, CHILD(list) != NULL);
    }
    if (!count) {
        g_object_ref_sink(tiles);
        g_object_unref(tiles);
        g_object_ref_sink(list);
        g_object_unref(list);
        APP(b,
            title(spaces ? "Start with a note or a board." : "Drop files here or press Ctrl+O to open.",
                  "muted"));
    }
    if (!spaces && pref("history", 1)) {
        S(session) = get("session", "[]");
        if (!EQ(session, "[]"))
            line_button(b, s, "document-open-recent-symbolic", "Continue previous session", "Continue",
                        "home-row");
    }
}
#include "motion_math.h"
static int shell_motion_duration(void) {
    gboolean enabled = TRUE;
    g_object_get(gtk_settings_get_default(), "gtk-enable-animations", &enabled, NULL);
    return enabled && pref("motion", 1) ? CLAMP(pref("speed", 160), 0, 300) * 2 : 0;
}
#include "tab_motion.h"
// A frame-clock-driven indicator, not a continuously running animation.
// GTK buttons retain their own semantics, focus and hit regions.
typedef struct {
    W *nav, *paint;
    char *selected;
    double top, bottom, from_top, from_bottom;
    gint64 start;
    guint tick;
    int duration;
    gboolean valid;
} NavMotion;
static void nav_motion_free(gpointer data) {
    NavMotion *m = data; g_free(m->selected); g_free(m);
}
static gboolean nav_bounds(NavMotion *m, graphene_rect_t *r) {
    for (W *w=CHILD(m->nav); w; w=NEXT(w))
        if (m->selected && EQ(m->selected,g_object_get_data(G_OBJECT(w),"act")))
            return gtk_widget_compute_bounds(w,m->paint,r) && r->size.height>0;
    return FALSE;
}
static gboolean nav_frame(W *w, GdkFrameClock *clock, gpointer data) {
    NavMotion *m=data; graphene_rect_t r;
    if (!nav_bounds(m,&r) || !gtk_widget_get_mapped(w)) { m->tick=0; m->valid=FALSE; return G_SOURCE_REMOVE; }
    gint64 now=gdk_frame_clock_get_frame_time(clock);
    if (!m->start) m->start=now;
    double progress=(now-m->start)/(1000.*MAX(1,m->duration));
    prism_motion_edges(m->from_top,m->from_bottom,r.origin.y,r.origin.y+r.size.height,progress,&m->top,&m->bottom);
    gtk_widget_queue_draw(w);
    if (progress>=1) { m->tick=0; return G_SOURCE_REMOVE; }
    return G_SOURCE_CONTINUE;
}
static void nav_paint(GtkDrawingArea *area, cairo_t *c, int width, int height, gpointer data) {
    NavMotion *m=data; graphene_rect_t r;
    if (!nav_bounds(m,&r)) { m->valid=FALSE; return; }
    if (!m->tick) { m->top=r.origin.y; m->bottom=m->top+r.size.height; }
    m->valid=TRUE;
    GdkRGBA color; gtk_widget_get_color(GTK_WIDGET(area), &color);
    double x=r.origin.x+2,y=m->top+2,w=r.size.width-4,h=m->bottom-m->top-4;
    if (w<=0 || h<=0) return;
    double radius=MIN(10.,MIN(w,h)/2.);
    cairo_new_sub_path(c);
    cairo_arc(c,x+w-radius,y+radius,radius,-G_PI_2,0);
    cairo_arc(c,x+w-radius,y+h-radius,radius,0,G_PI_2);
    cairo_arc(c,x+radius,y+h-radius,radius,G_PI_2,G_PI);
    cairo_arc(c,x+radius,y+radius,radius,G_PI,3*G_PI_2);
    cairo_close_path(c);
    cairo_pattern_t *glass = cairo_pattern_create_linear(x,y,x+w,y+h);
    cairo_pattern_add_color_stop_rgba(glass,0,color.red,color.green,color.blue,.30);
    cairo_pattern_add_color_stop_rgba(glass,1,color.red,color.green,color.blue,.075);
    cairo_set_source(c,glass); cairo_fill_preserve(c); cairo_pattern_destroy(glass);
    cairo_set_source_rgba(c,color.red,color.green,color.blue,.35); cairo_set_line_width(c,1); cairo_stroke(c);
    // A compact leading rail emphasizes selection without competing with the label.
    cairo_set_source_rgba(c,color.red,color.green,color.blue,.95);
    cairo_set_line_width(c,2.5); cairo_set_line_cap(c,CAIRO_LINE_CAP_ROUND);
    cairo_move_to(c,x+2,y+MIN(8.,h/3)); cairo_line_to(c,x+2,y+h-MIN(8.,h/3)); cairo_stroke(c);
}
static W *nav_container(Shell *s) {
    W *overlay=gtk_overlay_new();
    s->nav=box(1,3); cl(s->nav,"fluid-nav");
    gtk_overlay_set_child(GTK_OVERLAY(overlay),s->nav);
    W *paint=cl(gtk_drawing_area_new(),"nav-light");
    gtk_widget_set_can_target(paint,FALSE);
    gtk_widget_set_halign(paint,GTK_ALIGN_FILL); gtk_widget_set_valign(paint,GTK_ALIGN_FILL);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay),paint);
    NavMotion *m=g_new0(NavMotion,1); m->nav=s->nav; m->paint=paint;
    g_object_set_data_full(G_OBJECT(paint),"nav-motion",m,nav_motion_free);
    g_object_set_data(G_OBJECT(s->nav),"nav-motion",m);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(paint),nav_paint,m,NULL);
    return overlay;
}
static void nav_select(Shell *s,const char *id,gboolean animate) {
    NavMotion *m=g_object_get_data(G_OBJECT(s->nav),"nav-motion");
    if (!m) return;
    gboolean changed=!EQ(m->selected,id);
    if (m->tick && (changed || !animate)) { gtk_widget_remove_tick_callback(m->paint,m->tick); m->tick=0; }
    if (changed) { g_free(m->selected); m->selected=g_strdup(id); }
    gboolean found=FALSE;
    for (W *w=CHILD(s->nav); w; w=NEXT(w)) {
        gboolean selected=EQ(id,g_object_get_data(G_OBJECT(w),"act"));
        if (selected) { cl(w,"chosen"); found=TRUE; }
        else gtk_widget_remove_css_class(w,"chosen");
    }
    m->duration=shell_motion_duration();
    if (found && changed && animate && m->valid && pref("motion",1) && m->duration>0 &&
        gtk_widget_get_mapped(m->paint)) {
        m->from_top=m->top; m->from_bottom=m->bottom; m->start=0;
        m->tick=gtk_widget_add_tick_callback(m->paint,nav_frame,m,NULL);
    }
    if (!found) m->valid=FALSE;
    gtk_widget_queue_draw(m->paint);
}
static void page_view(Shell *s, const char *id) {
    if (!s->stack)
        return;
    if (s->zen && !EQ(id, "Tabs")) {
        s->zen = 0;
        panels(s);
    }
    if (EQ(id, "Home") || EQ(id, "Spaces"))
        home_page(s, EQ(id, "Spaces"));
    gtk_stack_set_visible_child_name(GTK_STACK(s->stack), EQ(id, "Spaces") ? "Home" : id);
    nav_select(s,id,TRUE);
    gtk_widget_set_visible(s->info, EQ(id, "Tabs") && !s->zen && !(s->panels & 2));
}
static void sidebar(Shell *s) {
    gboolean rail = s->mode == 1;
    clear(s->nav);
    const char *names[] = {"Home", "Files", "Spaces", "Tabs", "Tools", "Connect", NULL};
    const char *icons[] = {"go-home-symbolic", "folder-symbolic", "view-grid-symbolic",
                           "view-paged-symbolic", "applications-engineering-symbolic", "network-transmit-receive-symbolic"};
    for (int i = 0; names[i]; i++) {
        const char *text = EQ(names[i], "Tabs") ? "Open tabs" : names[i];
        W *w = line_button(s->nav, s, icons[i], rail ? "" : text, names[i], "nav");
        if (rail)
            cl(w, "railbutton");
        gtk_widget_set_tooltip_text(w, text);
    }
    NavMotion *motion=g_object_get_data(G_OBJECT(s->nav),"nav-motion");
    const char *selected=motion&&motion->selected?motion->selected:gtk_stack_get_visible_child_name(GTK_STACK(s->stack));
    nav_select(s,selected?selected:"Home",FALSE);
    gtk_widget_set_visible(s->sections, !rail);
    gtk_widget_set_visible(s->foot, !rail);
    if (rail)
        cl(s->side, "rail");
    else
        gtk_widget_remove_css_class(s->side, "rail");
    gtk_widget_set_hexpand(s->side, FALSE);
    gtk_widget_set_size_request(s->side, rail ? 54 : 155, -1);
    gtk_paned_set_position(GTK_PANED(s->split), rail ? 58 : pref("width", 190));
}
static void set_width(W *w, GParamSpec *p, Shell *s) {
    int n = gtk_paned_get_position(GTK_PANED(w));
    if (!s->zen && !s->mode && n >= 165 && n <= 450)
        num("width", n);
}
static void location_update(Shell *s) {
    if (!s->crumb)
        return;
    clear(s->crumb);
    // Multi-segment clickable breadcrumbs (shows up to the last 4 segments).
    GPtrArray *parts = g_ptr_array_new_with_free_func(g_free);
    GPtrArray *paths = g_ptr_array_new_with_free_func(g_free);
    S(cur) = g_strdup(s->folder ? s->folder : "/");
    for (int depth = 0; depth < 32; depth++) {
        S(parent) = g_path_get_dirname(cur);
        gboolean root = EQ(parent, cur);
        S(name) = root ? g_strdup("/") : g_path_get_basename(cur);
        g_ptr_array_add(parts, g_steal_pointer(&name));
        g_ptr_array_add(paths, g_strdup(cur));
        if (root) break;
        g_free(cur);
        cur = g_steal_pointer(&parent);
    }
    int total = (int)parts->len;
    if (total > 4) {
        S(root_act) = F("Open:%s", (const char *)g_ptr_array_index(paths, total - 1));
        cmd(s->crumb, s, NULL, "/", root_act);
        APP(s->crumb, cl(label("…"), "mini"));
        APP(s->crumb, cl(icon("go-next-symbolic"), "mini"));
    }
    int begin = (total > 4) ? 3 : total - 1;
    for (int i = begin; i >= 0; i--) {
        const char *seg = g_ptr_array_index(parts, i);
        const char *target = g_ptr_array_index(paths, i);
        if (i == 0) {
            APP(s->crumb, cl(wide(label(seg)), "filetitle"));
        } else {
            S(a) = F("Open:%s", target);
            cmd(s->crumb, s, NULL, seg, a);
            APP(s->crumb, cl(icon("go-next-symbolic"), "mini"));
        }
    }
    g_ptr_array_unref(parts);
    g_ptr_array_unref(paths);
    if (pref("history", 1) && gtk_directory_list_get_file(s->dir))
        put("last-folder", s->folder);
}
