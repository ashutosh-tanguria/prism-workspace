#include "render.h"
#include "sheet.h"
#include "recovery.h"
#include "history.h"
static Studio *studio_of(Doc *d) { return d ? g_object_get_data(G_OBJECT(d->root), "studio") : NULL; }
static void studio_load(Studio *s);
static void step_page(Studio *s, int dir);
static void presenter_update(Studio *s);
// Update only the exact revision opened by this editor, including across processes.
static gboolean commit_project(const char *key, const char *data, const char *previous) {
    sqlite3_stmt *q = NULL;
    const char *sql = previous ? "UPDATE state SET v=?2,t=unixepoch() WHERE k=?1 AND v=?3"
                               : "INSERT INTO state VALUES(?1,?2,unixepoch())";
    if (sqlite3_prepare_v2(db, sql, -1, &q, NULL) != SQLITE_OK)
        return FALSE;
    sqlite3_bind_text(q, 1, key, -1, SQLITE_STATIC);
    sqlite3_bind_text(q, 2, data, -1, SQLITE_STATIC);
    if (previous)
        sqlite3_bind_text(q, 3, previous, -1, SQLITE_STATIC);
    gboolean ok = sqlite3_step(q) == SQLITE_DONE && sqlite3_changes(db) == 1;
    sqlite3_finalize(q);
    return ok;
}
#include "assets.h"
static void studio_save(Studio *s) {
    if (s->timer) { g_source_remove(s->timer); s->timer = 0; }
    if (s->loading)
        return;
    if (s->chart) gtk_widget_queue_draw(s->chart);
    if (s->kind == SLIDES && !s->present) slide_stop(s->area);
    gtk_widget_queue_draw(s->area);
    if (!valid_project(s->root)) {
        s->d->dirty = TRUE;
        msg(s->d->s, "Project could not be saved • check size and available space");
        return;
    }
    remember_state(s);
    if (!save_manifest(s->d->path, s->root, &s->saved)) {
        s->d->dirty = TRUE;
        msg(s->d->s,
            "Changed elsewhere or storage unavailable • export a PRISM copy before closing");
        return;
    }
    s->d->dirty = FALSE;
    gtk_widget_remove_css_class(s->d->title, "dirty");
}
static gboolean studio_deferred_save(gpointer p) {
    Studio *s = p;
    s->timer = 0;
    studio_save(s);
    return G_SOURCE_REMOVE;
}
static void studio_schedule_save(Studio *s) {
    if (s->chart) gtk_widget_queue_draw(s->chart);
    if (s->kind == SLIDES && !s->present) slide_stop(s->area);
    s->d->dirty = TRUE;
    cl(s->d->title, "dirty");
    gtk_widget_queue_draw(s->area);
    if (s->timer) g_source_remove(s->timer);
    s->timer = g_timeout_add(450, studio_deferred_save, s);
}
static void studio_free(void *x) {
    Studio *s = x;
    if (s->timer) g_source_remove(s->timer);
    if (s->presenter_timer) g_source_remove(s->presenter_timer);
    if (s->presenter) {
        W *win = s->presenter;
        s->presenter = NULL;
        gtk_window_destroy(GTK_WINDOW(win));
    }
    g_free(s->saved);
    g_free(s->revision);
    json_object_put(s->root);
    g_queue_clear_full(&s->undo, g_free);
    g_queue_clear_full(&s->redo, g_free);
    g_free(s);
}
static void studio_history(W *w, Studio *s) {
    if (replay_edit(s, EQ(gtk_widget_get_tooltip_text(w), "Undo")))
        studio_load(s);
}
static char *body_text(W *w) {
    GtkTextBuffer *b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(w));
    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(b, &start, &end);
    return gtk_text_buffer_get_text(b, &start, &end, TRUE);
}
static void edit_body(GtkTextBuffer *b, Studio *s) {
    if (s->loading)
        return;
    S(t) = body_text(s->body);
    S(notes) = body_text(s->notes);
    setj(s->p, "body", js(t));
    setj(s->p, "notes", js(notes));
    s->part = 0;
    studio_schedule_save(s);
}
static void open_reference(W *w, Studio *s) {
    const char *url = TXT(s->source_url);
    g_autoptr(GUri) u = g_uri_parse(url,G_URI_FLAGS_NONE,NULL);
    if (!u || !g_str_has_prefix(url,"https://") || !g_uri_get_host(u) || !*g_uri_get_host(u) ||
        g_uri_get_userinfo(u) || strpbrk(url," \t\r\n\\")) {
        msg(s->d->s,"Use an HTTPS address without credentials");
        return;
    }
    gtk_show_uri(GTK_WINDOW(gtk_widget_get_root(w)),url,GDK_CURRENT_TIME);
}
static void page_detail(W *w, Studio *s) {
    if (s->loading)
        return;
    setj(s->p, w == s->source_url ? "sourceUrl" : w == s->header ? "header" : "footer", js(TXT(w)));
    studio_schedule_save(s);
}
static J *slide_selected(Studio *s) {
    if (s->kind != SLIDES || s->selected < 0 || (size_t)s->selected >= len(field(s->p, "layers")))
        return NULL;
    return at(field(s->p, "layers"), s->selected);
}
static void slide_sync_controls(Studio *s) {
    if (!s->object_effect)
        return;
    J *l = slide_selected(s);
    gboolean was_loading = s->loading;
    s->loading = TRUE;
    gtk_widget_set_sensitive(s->object_effect, l != NULL);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(s->object_effect),
                               l && field(l, "entrance") ? integer(l, "entrance") + 1 : 0);
    gboolean enabled = l && (field(l, "entrance") ? integer(l, "entrance") : integer(s->p, "entrance"));
    gtk_widget_set_sensitive(s->object_delay, enabled);
    gtk_widget_set_sensitive(s->object_duration, enabled);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(s->object_delay), l ? integer(l, "delayMs") : 0);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(s->object_duration), l ? integer(l, "durationMs") : 0);
    s->loading = was_loading;
}
static void slide_timing(W *w, Studio *s) {
    J *l = slide_selected(s);
    if (s->loading || !l)
        return;
    int value = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(w));
    if (w == s->object_duration && value && value < 50) {
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(w), 50);
        return;
    }
    remember_state(s);
    slide_stop(s->area);
    const char *key = w == s->object_delay ? "delayMs" : "durationMs";
    if (value)
        setj(l, key, jd(value));
    else
        json_object_object_del(l, key);
    studio_save(s);
}
static void option(W *w, GParamSpec *p, Studio *s) {
    if (s->loading)
        return;
    remember_state(s);
    int n = gtk_drop_down_get_selected(GTK_DROP_DOWN(w));
    if (n<0) return;
    if (s->kind == SLIDES)
        slide_stop(s->area);
    if (w == s->object_effect) {
        J *l = slide_selected(s);
        if (!l)
            return;
        if (n)
            setj(l, "entrance", jd(n - 1));
        else
            json_object_object_del(l, "entrance");
        slide_sync_controls(s);
    } else if (w == s->slide_transition)
        setj(s->p, "transition", jd(n));
    else if (w == s->slide_entrance) {
        setj(s->p, "entrance", jd(n));
        slide_sync_controls(s);
    } else if (w == s->slide_layout)
        setj(s->p, "slideLayout", jd(n));
    else if (w == s->margin) {
        json_object_object_del(s->p,"inset");
        setj(s->p, "margin", jd(n));
    } else if (w == s->layout) {
        if (s->kind==DOCUMENT || s->kind==ART) {
            setj(s->p,"pageWidth",jd(sizes[n][0]));
            setj(s->p,"pageHeight",jd(sizes[n][1]));
            json_object_object_del(s->p,"inset");
        } else setj(s->root, "layout", jd(n));
    }
    else {
        if (w==s->paper) json_object_object_del(s->p,"slideBackground");
        setj(s->p, w == s->paper ? "paper" : "font", jd(n));
    }
    s->part = 0;
    studio_save(s);
}
typedef struct {
    Studio *s;
    int index;
} SlideThumb;
static void slide_thumb_draw(GtkDrawingArea *a, cairo_t *c, int width, int height, void *data) {
    SlideThumb *t = data;
    Studio *s = t->s;
    if (t->index < 0 || t->index >= (int)len(s->pages))
        return;
    J *page = at(s->pages, t->index);
    double w = page_dimension(s->root, page, 0), h = page_dimension(s->root, page, 1);
    width = MAX(1, width); height = MAX(1, height);
    cairo_set_source_rgb(c, .93, .93, .93);
    cairo_paint(c);
    double scale = MIN(width / w, height / h);
    cairo_translate(c, (width - w * scale) / 2, (height - h * scale) / 2);
    cairo_scale(c, scale, scale);
    draw_page(c, s->root, t->index, 0, -1);
}
static gboolean slide_deferred_load(gpointer data) {
    studio_load(data);
    return G_SOURCE_REMOVE;
}
static void slide_thumb_pick(W *w, Studio *s) {
    s->index = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "page"));
    g_idle_add(slide_deferred_load, s);
}
static void slide_thumb_move(W *w, Studio *s) {
    int i = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "page"));
    int dir = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "dir"));
    int j = i + dir, n = len(s->pages);
    if (i < 0 || i >= n || j < 0 || j >= n)
        return;
    remember_state(s);
    J *a = s->pages, *x = json_object_get(at(a, i)), *y = json_object_get(at(a, j));
    json_object_array_put_idx(a, i, y);
    json_object_array_put_idx(a, j, x);
    s->index = j;
    g_idle_add(slide_deferred_load, s);
}
static void slide_strip(Studio *s) {
    if (!s->slide_list)
        return;
    clear(s->slide_list);
    for (size_t i = 0; i < len(s->pages); i++) {
        W *row = box(0, 4);
        APP(s->slide_list, row);
        W *pick = gtk_button_new();
        cl(pick, "flat");
        W *area = gtk_drawing_area_new();
        gtk_widget_set_size_request(area, 128, 72);
        SlideThumb *thumb = g_new0(SlideThumb, 1);
        thumb->s = s;
        thumb->index = (int)i;
        gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(area), slide_thumb_draw, thumb,
                                       (GDestroyNotify)g_free);
        gtk_button_set_child(GTK_BUTTON(pick), area);
        g_object_set_data(G_OBJECT(pick), "page", GINT_TO_POINTER((int)i));
        S(tip) = F("Go to slide %zu", i + 1);
        gtk_widget_set_tooltip_text(pick, tip);
        ON(pick, "clicked", slide_thumb_pick, s);
        APP(row, pick);
        W *side = box(1, 2);
        APP(row, side);
        S(num) = F("%zu", i + 1);
        APP(side, cl(label(num), "mini"));
        W *up = btn(side, "go-up-symbolic", "Move earlier", slide_thumb_move, s);
        g_object_set_data(G_OBJECT(up), "page", GINT_TO_POINTER((int)i));
        g_object_set_data(G_OBJECT(up), "dir", GINT_TO_POINTER(-1));
        gtk_widget_set_sensitive(up, i > 0);
        W *down = btn(side, "go-down-symbolic", "Move later", slide_thumb_move, s);
        g_object_set_data(G_OBJECT(down), "page", GINT_TO_POINTER((int)i));
        g_object_set_data(G_OBJECT(down), "dir", GINT_TO_POINTER(1));
        gtk_widget_set_sensitive(down, i + 1 < len(s->pages));
        if ((int)i == s->index)
            cl(pick, "suggested-action");
    }
}
static void studio_load(Studio *s) {
    if (s->kind == SLIDES && !s->present)
        slide_stop(s->area);
    s->d->serial = ++sequence;
    s->loading = TRUE;
    s->index = CLAMP(s->index, 0, (int)len(s->pages) - 1);
    s->p = at(s->pages, s->index);
    s->part = 0;
    s->selected = -1;
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(s->body)), str(s->p, "body"), -1);
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(s->notes)), str(s->p, "notes"), -1);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(s->paper), integer(s->p, "paper"));
    gtk_drop_down_set_selected(GTK_DROP_DOWN(s->face), integer(s->p, "font"));
    guint preset=integer(s->root,"layout");
    if (field(s->p,"pageWidth")) {
        preset=GTK_INVALID_LIST_POSITION;
        for (int j=0;j<8;j++) if (sizes[j][0]==integer(s->p,"pageWidth") && sizes[j][1]==integer(s->p,"pageHeight")) preset=j;
    }
    gtk_drop_down_set_selected(GTK_DROP_DOWN(s->layout),preset);
    if (s->slide_layout) {
        slide_sync_controls(s);
        gtk_drop_down_set_selected(GTK_DROP_DOWN(s->slide_layout), integer(s->p, "slideLayout"));
        gtk_drop_down_set_selected(GTK_DROP_DOWN(s->slide_transition), slide_choice(s->p, "transition", 4));
        gtk_drop_down_set_selected(GTK_DROP_DOWN(s->slide_entrance), slide_choice(s->p, "entrance", 2));
    }
    if (s->source_url) gtk_editable_set_text(GTK_EDITABLE(s->source_url),str(s->p,"sourceUrl") ?: "");
    if (s->header) {
        gtk_editable_set_text(GTK_EDITABLE(s->header), str(s->p, "header") ?: "");
        gtk_editable_set_text(GTK_EDITABLE(s->footer), str(s->p, "footer") ?: "");
        gtk_drop_down_set_selected(GTK_DROP_DOWN(s->margin), field(s->p,"inset")?GTK_INVALID_LIST_POSITION:integer(s->p, "margin"));
    }
    S(n) = F("%d / %d", s->index + 1, (int)len(s->pages));
    gtk_label_set_text(GTK_LABEL(s->page), n);
    if (s->grid) {
        gtk_editable_set_text(GTK_EDITABLE(s->sheet_name), str(s->p, "body"));
        sheet_refresh(s);
    }
    s->loading = FALSE;
    if (s->kind == SLIDES)
        slide_strip(s);
    if (s->presenter) presenter_update(s);
    studio_save(s);
}
static void presenter_update(Studio *s) {
    if (!s->presenter || !s->presenter_info || !s->presenter_notes) return;
    if (!s->presenter_start) s->presenter_start = g_get_monotonic_time();
    gint64 seconds = MAX(0, (g_get_monotonic_time() - s->presenter_start) / 1000000);
    int total = (int)len(s->pages);
    J *next = s->index + 1 < total ? at(s->pages, s->index + 1) : NULL;
    const char *body = next ? str(next, "body") : "";
    if (!body) body = "";
    const char *line_end = strchr(body, '\n');
    gsize bytes = line_end ? (gsize)(line_end - body) : strlen(body);
    S(clip) = g_utf8_substring(body, 0, MIN(60, g_utf8_strlen(body, (gssize)bytes)));
    const char *next_label = next ? (*clip ? clip : "Untitled slide") : "End of presentation";
    S(info) = F("Slide %d / %d   •   %02d:%02d   •   Next: %s", s->index + 1, total,
                (int)(seconds / 60), (int)(seconds % 60), next_label);
    gtk_label_set_text(GTK_LABEL(s->presenter_info), info);
    const char *notes = str(s->p, "notes");
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(s->presenter_notes)),
                             notes && *notes ? notes : "No speaker notes for this slide.", -1);
}
static gboolean presenter_closed(W *win, Studio *s) {
    (void)win;
    if (s->presenter_timer) g_source_remove(s->presenter_timer);
    s->presenter_timer = 0;
    s->presenter = s->presenter_info = s->presenter_notes = NULL;
    return FALSE;
}
static gboolean presenter_tick(gpointer data) {
    Studio *s = data;
    if (!s->presenter) { s->presenter_timer = 0; return G_SOURCE_REMOVE; }
    presenter_update(s);
    return G_SOURCE_CONTINUE;
}
static void presenter_step(W *w, Studio *s) {
    step_page(s, EQ(gtk_widget_get_tooltip_text(w), "Next") ? 1 : -1);
}
static void presenter_open(W *w, Studio *s) {
    (void)w;
    if (s->kind != SLIDES) return;
    if (s->presenter) {
        gtk_window_present(GTK_WINDOW(s->presenter));
        presenter_update(s);
        return;
    }
    s->presenter_start = g_get_monotonic_time();
    s->presenter = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(s->presenter), "Presenter notes");
    gtk_window_set_default_size(GTK_WINDOW(s->presenter), 560, 440);
    gtk_window_set_transient_for(GTK_WINDOW(s->presenter), GTK_WINDOW(s->d->s->win));
    ON(s->presenter, "close-request", presenter_closed, s);
    W *content = pad(box(1, 10), 16);
    gtk_window_set_child(GTK_WINDOW(s->presenter), content);
    APP(content, s->presenter_info = cl(label(""), "section"));
    W *row = box(0, 6);
    APP(content, row);
    btn(row, "go-previous-symbolic", "Previous", presenter_step, s);
    btn(row, "go-next-symbolic", "Next", presenter_step, s);
    s->presenter_notes = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(s->presenter_notes), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(s->presenter_notes), GTK_WRAP_WORD_CHAR);
    gtk_widget_set_vexpand(s->presenter_notes, TRUE);
    APP(content, scroll(s->presenter_notes));
    gtk_window_present(GTK_WINDOW(s->presenter));
    if (!s->presenter_timer) s->presenter_timer = g_timeout_add(1000, presenter_tick, s);
    presenter_update(s);
}
#include "outline.h"
static void step_page(Studio *s, int dir) {
    int previous = s->index, part = s->part;
    if (s->kind != SHEET && s->part + dir >= 0 && s->part + dir < s->parts) {
        s->part += dir;
        if (s->present)
            slide_start(s, previous, part, dir);
        if (s->presenter) presenter_update(s);
        gtk_widget_queue_draw(s->area);
        return;
    }
    if (s->index + dir >= 0 && s->index + dir < (int)len(s->pages)) {
        s->index += dir;
        studio_load(s);
        if (s->present)
            slide_start(s, previous, part, dir);
        if (s->presenter) presenter_update(s);
    }
}
static void page_command(W *w, Studio *s) {
    const char *cmd = gtk_widget_get_tooltip_text(w);
    int n = len(s->pages), i = s->index;
    J *a = s->pages;
    if (EQ(cmd, "Previous") || EQ(cmd, "Next")) {
        step_page(s, EQ(cmd, "Next") ? 1 : -1);
        return;
    }
    if (s->kind == SHEET) {
        if (EQ(cmd,"Remove page") && sheet_referenced(s)) {
            msg(s->d->s,"Other sheets reference this sheet. Update those formulas before deleting it.");
            return;
        }
        // Stabilize implicit titles before reordering or removing sheets.
        for (int j = 0; j < n; j++) {
            J *page = at(a,j);
            if (!*str(page,"body")) {
                S(name) = F("Sheet%d",j+1);
                setj(page,"body",js(name));
            }
        }
    }
    remember_state(s);
    if (EQ(cmd, "New page") || EQ(cmd, "Duplicate")) {
        if (EQ(cmd, "Duplicate") &&
            strlen(encode(s->root)) + strlen(encode(s->p)) + 1 > PROJECT_LIMIT) {
            msg(s->d->s, "Duplicate would exceed 32 MiB");
            return;
        }
        if (n >= 100) {
            msg(s->d->s, "100 pages per project");
            return;
        }
        J *p = EQ(cmd, "Duplicate") ? json_tokener_parse(encode(s->p))
                                    : new_page("", integer(s->p, "paper"));
        if (EQ(cmd,"New page") && (s->kind==ART || s->kind==DOCUMENT)) {
            const char *keys[]={"pageWidth","pageHeight","inset","margin","gridStep","slideBackground"};
            for (int i=0;i<6;i++) if (field(s->p,keys[i])) setj(p,keys[i],json_object_get(field(s->p,keys[i])));
        }
        if (s->kind == SHEET) {
            char title[32];
            int suffix = n + 1;
            do { g_snprintf(title,sizeof title,"Sheet%d",suffix++); } while (sheet_lookup(a,title) != -1);
            setj(p,"body",js(title));
        }
        if (s->kind == SHEET && integer(s->p, "date1904"))
            setj(p, "date1904", json_object_new_int(1));
        if (s->kind == SLIDES && EQ(cmd, "New page")) {
            setj(p, "slideLayout", jd(integer(s->p, "slideLayout")));
            setj(p, "font", jd(integer(s->p, "font")));
        }
        push(a, p);
        s->index = n;
    } else if (EQ(cmd, "Remove page")) {
        if (n > 1)
            json_object_array_del_idx(a, i, 1);
    } else {
        int j = i + (EQ(cmd, "Move earlier") ? -1 : 1);
        if (j >= 0 && j < n) {
            J *x = json_object_get(at(a, i)), *y = json_object_get(at(a, j));
            json_object_array_put_idx(a, i, y);
            json_object_array_put_idx(a, j, x);
            s->index = j;
        }
    }
    studio_load(s);
}
// Preserve alignment independently from the paragraph's heading or list style.
static char *paragraph_style(const char *line, const char *code) {
    gboolean aligned = line[0]=='^' && line[1] && strchr("lcrj",line[1]) && line[2]==' ';
    const char *content = line + (aligned ? 3 : 0);
    if (*code=='^') return F("%s%s", EQ(code,"^l ") ? "" : code, content);
    const char *styles[] = {"# ","## ","- ","[ ] ",NULL};
    const char *old = "";
    for (int i=0; styles[i]; i++)
        if (g_str_has_prefix(content,styles[i])) { old=styles[i]; break; }
    return F("%.*s%s%s",aligned ? 3 : 0,line,EQ(old,code) ? "" : code,content+strlen(old));
}
static void format_selection(Studio *s, const char *code) {
    GtkTextBuffer *b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(s->body));
    GtkTextIter a, z;
    gboolean selected = gtk_text_buffer_get_selection_bounds(b,&a,&z);
    if (!selected) {
        gtk_text_buffer_get_iter_at_mark(b, &a, gtk_text_buffer_get_insert(b));
        z = a;
    }
    gboolean block = strchr("^#-[",*code)!=NULL;
    int original = gtk_text_iter_get_offset(&a);
    if (block) {
        if (selected && gtk_text_iter_starts_line(&z)) gtk_text_iter_backward_char(&z);
        gtk_text_iter_set_line_offset(&a,0);
        if (!gtk_text_iter_ends_line(&z)) gtk_text_iter_forward_to_line_end(&z);
    } else if (selected && !gtk_text_iter_get_line_offset(&z)) {
        gtk_text_iter_backward_char(&z);
    }
    S(text) = gtk_text_buffer_get_text(b,&a,&z,FALSE);
    g_auto(GStrv) lines = g_strsplit(text,"\n",-1);
    GString *result = g_string_new(NULL);
    if (!*text) g_string_append_printf(result,"%s%s",EQ(code,"^l ") ? "" : code,block ? "" : code);
    for (int i=0; lines[i]; i++) {
        if (i) g_string_append_c(result,'\n');
        const char *line = lines[i];
        if (block) {
            S(styled) = paragraph_style(line,code);
            g_string_append(result,styled);
        } else if (*line) {
            // Keep structural prefixes outside inline emphasis.
            if (i || gtk_text_iter_starts_line(&a)) {
                if (line[0]=='^' && line[1] && strchr("lcrj",line[1]) && line[2]==' ') {
                    g_string_append_len(result,line,3);
                    line += 3;
                }
                const char *styles[] = {"# ","## ","- ","[ ] ",NULL};
                for (int j=0; styles[j]; j++) if (g_str_has_prefix(line,styles[j])) {
                    g_string_append(result,styles[j]);
                    line += strlen(styles[j]);
                    break;
                }
            }
            if (strlen(line)>=4 && g_str_has_prefix(line,code) && g_str_has_suffix(line,code))
                g_string_append_len(result,line+2,strlen(line)-4);
            else if (*line)
                g_string_append_printf(result,"%s%s%s",code,line,code);
        }
    }
    S(replacement) = g_string_free(result,FALSE);
    int start = gtk_text_iter_get_offset(&a);
    int delta = g_utf8_strlen(replacement,-1) - g_utf8_strlen(text,-1);
    gtk_text_buffer_begin_user_action(b);
    gtk_text_buffer_delete(b,&a,&z);
    gtk_text_buffer_insert(b,&a,replacement,-1);
    if (selected) {
        gtk_text_buffer_get_iter_at_offset(b,&z,start);
        gtk_text_buffer_select_range(b,&a,&z);
    } else {
        if (block) gtk_text_buffer_get_iter_at_offset(b,&a,MAX(start,original+delta));
        else gtk_text_iter_backward_chars(&a,2);
        gtk_text_buffer_place_cursor(b,&a);
    }
    gtk_text_buffer_end_user_action(b);
    gtk_widget_grab_focus(s->body);
}
static void format_click(W *w, Studio *s) {
    format_selection(s, g_object_get_data(G_OBJECT(w), "code"));
}
static void export_click(W *w, Studio *s) {
    W *b = gtk_widget_get_parent(w);
    guint type = gtk_drop_down_get_selected(GTK_DROP_DOWN(CHILD(b)));
    const char *p = TXT(NEXT(CHILD(b)));
    if (!g_path_is_absolute(p)) {
        gtk_label_set_text(GTK_LABEL(NEXT(NEXT(CHILD(b)))), "Use a full destination path");
        return;
    }
    guint office_index = s->kind == SHEET ? 6 : 5;
    guint png_all_index = s->kind == SHEET ? 8 : s->kind == ART ? 6 : 7;
    if (type == png_all_index) {
        if (!author_export_png_pages(s->root, p)) {
            gtk_label_set_text(GTK_LABEL(NEXT(NEXT(CHILD(b)))),
                               "Cannot export PNG pages • choose a writable empty folder path");
            return;
        }
        dismiss(w);
        msg(s->d->s, "All-page PNG export saved");
        return;
    }
    if (s->kind==ART && type==5) type=8;
    gboolean original = g_object_get_data(G_OBJECT(w),"original") != NULL;
    if (original || type == office_index || type == office_index + 1) {
        S(snapshot) = scratch("prism");
        if (!author_export(s->root, s->index, 2, snapshot)) {
            msg(s->d->s, "Cannot prepare Office export");
            return;
        }
        job(s->d->s, NULL, original ? "office-original" : type == office_index ? "office-export" : "odf-export", p, (char *[]){snapshot, NULL}, NULL);
        dismiss(w);
        return;
    }
    gboolean ok = type == 5 ? sheet_csv_book(s->pages, s->p, p) : author_export(s->root, s->index, type, p);
    if (!ok) {
        gtk_label_set_text(GTK_LABEL(NEXT(NEXT(CHILD(b)))),
                           "Cannot write • choose a new, writable destination");
        return;
    }
    dismiss(w);
    msg(s->d->s, "Export saved • editable project retained");
}
static void studio_print_done(GObject *source, GAsyncResult *result, gpointer data) {
    GWeakRef *parent = data;
    g_autoptr(GObject) window = g_weak_ref_get(parent);
    g_autoptr(GError) error = NULL;
    if (!gtk_print_dialog_print_file_finish(GTK_PRINT_DIALOG(source), result, &error)
        && window && error && !g_error_matches(error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED)
        && !g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
        GtkAlertDialog *alert = gtk_alert_dialog_new("Printing failed");
        gtk_alert_dialog_set_detail(alert, error->message);
        gtk_alert_dialog_show(alert, GTK_WINDOW(window));
        g_object_unref(alert);
    }
    const char *path = g_object_get_data(source, "print-path");
    if (path) g_unlink(path);
    g_weak_ref_clear(parent);
    g_free(parent);
}
static void studio_print(W *w, Studio *s) {
    (void)w;
    S(pdf) = scratch("pdf");
    if (!author_export(s->root, 0, 0, pdf)) {
        msg(s->d->s, "Cannot prepare print-ready PDF");
        return;
    }
    g_autoptr(GFile) file = g_file_new_for_path(pdf);
    GtkPrintDialog *print = gtk_print_dialog_new();
    g_object_set_data_full(G_OBJECT(print), "print-path", g_strdup(pdf), g_free);
    GWeakRef *parent = g_new0(GWeakRef, 1);
    g_weak_ref_init(parent, s->d->s->win);
    gtk_print_dialog_print_file(print, GTK_WINDOW(s->d->s->win), NULL, file, NULL, studio_print_done, parent);
    g_object_unref(print);
}
static void studio_export(W *w, Studio *s) {
    W *b = dialog(s->d->s, "Export a copy", 485, 235);
    const char *formats[] = {"PDF  ·  All pages",
                             "PNG  ·  Current page, first panel",
                             "PRISM  ·  Editable JSON",
                             "Markdown  ·  Body text only",
                             "Text  ·  Speaker notes only",
                             s->kind == SHEET ? "CSV  ·  Current sheet values" :
                             s->kind == DOCUMENT ? "DOCX  ·  Text, headings and inline pictures" :
                             s->kind == SLIDES ? "PPTX  ·  Layouts, objects and notes" : "SVG · Current artboard",
                             s->kind == SHEET ? "XLSX  ·  Cells and workbook formulas" :
                             s->kind == DOCUMENT ? "ODT · Text and headings only" :
                             s->kind == SLIDES ? "ODP · Text, object frames and notes" : "PNG  ·  All pages to folder",
                             s->kind == SHEET ? "ODS · Values and local formulas only" :
                             s->kind == ART ? NULL : "PNG  ·  All pages to folder",
                             s->kind == SHEET ? "PNG  ·  All pages to folder" : NULL,
                             NULL};
    APP(b, gtk_drop_down_new_from_strings(formats));
    APP(b, entry("Full output path including extension"));
    APP(b, cl(label("Only PRISM preserves every editable layer."), "muted"));
    W *actions = box(0, 8); APP(b, actions);
    cl(btn(actions, NULL, "Print · All pages…", studio_print, s), "suggested-action");
    cl(btn(actions, NULL, "Export", export_click, s), "suggested-action");
    if (field(s->root,"officeSource")) {
        APP(b,label("PRISM copies include the entire original, including hidden data."));
        W *extract=btn(b,NULL,"Save unedited original to path above",export_click,s);
        g_object_set_data(G_OBJECT(extract),"original",s);
        gtk_widget_set_tooltip_text(extract,"Use the original Office extension. Treat embedded files as untrusted.");
    }
}
static void toggle_present(W *w, Studio *s) {
    slide_stop(s->area);
    s->present = !s->present;
    if (s->presenter) {
        if (s->present) {
            s->presenter_start = g_get_monotonic_time();
            gtk_window_present(GTK_WINDOW(s->presenter));
            presenter_update(s);
        } else gtk_widget_set_visible(s->presenter, FALSE);
    }
    gtk_widget_set_visible(s->editor, !s->present);
    s->d->s->zen = s->present ? PURE : NORMAL;
    panels(s->d->s);
    if (s->present)
        gtk_window_fullscreen(GTK_WINDOW(s->d->s->win));
    else
        gtk_window_unfullscreen(GTK_WINDOW(s->d->s->win));
    if (s->present)
        slide_start(s, -1, 0, 1);
    gtk_widget_queue_draw(s->area);
}
static void inline_cursor(GtkTextBuffer *buffer, GParamSpec *property, gpointer data) {
    Studio *s = data;
    if (s->loading || !s->p)
        return;
    s->follow_cursor = TRUE;
    gtk_widget_queue_draw(s->area);
    GtkTextIter pos, start, end;
    gtk_text_buffer_get_iter_at_mark(buffer, &pos, gtk_text_buffer_get_insert(buffer));
    start = end = pos;
    gtk_text_iter_backward_chars(&start, 12);
    gtk_text_iter_forward_chars(&end, 12);
    S(text) = gtk_text_buffer_get_text(buffer, &start, &end, TRUE);
    const char *cursor = g_utf8_offset_to_pointer(text, gtk_text_iter_get_offset(&pos) -
                                                        gtk_text_iter_get_offset(&start));
    J *layers = field(s->p, "layers");
    for (size_t i = 0; i < len(layers); i++) {
        int id = integer(at(layers, i), "inline");
        if (id < 1 || id > 64)
            continue;
        S(marker) = F("[[image:%d]]", id);
        const char *match = strstr(text, marker);
        if (match && cursor >= match && cursor <= match + strlen(marker)) {
            s->selected = i;
            return;
        }
    }
    if (s->selected >= 0 && (size_t)s->selected < len(layers) &&
        integer(at(layers, s->selected), "inline"))
        s->selected = -1;
}
static void insert_render(Doc *d, const char *file) {
    Studio *s = studio_of(d);
    if (!s)
        return;
    g_autoptr(GdkTexture) t = gdk_texture_new_from_filename(file, NULL);
    g_unlink(file);
    J *layers = field(s->p, "layers");
    if (!t || len(layers) >= 64 || strlen(encode(s->root)) > 24000000) {
        msg(d->s, "Cannot add this image");
        return;
    }
    J *l = image_object(t, NULL, integer(s->root, "layout"), FALSE);
    if (l && field(s->p,"pageWidth")) {
        double w=page_dimension(s->root,s->p,0),h=page_dimension(s->root,s->p,1);
        double scale=.48*MIN(w/val(l,"pw"),h/val(l,"ph"));
        setj(l,"w",jd(MAX(1.,val(l,"pw")*scale))); setj(l,"h",jd(MAX(1.,val(l,"ph")*scale)));
        setj(l,"x",jd((w-val(l,"w"))/2)); setj(l,"y",jd((h-val(l,"h"))/2));
    }
    if (!l)
        return;
    remember_state(s);
    if (s->kind == DOCUMENT) {
        int id = 1;
        while (inline_picture(s->p, id))
            id++;
        setj(l, "inline", jd(id));
        S(marker) = F("[[image:%d]]", id);
        gtk_text_buffer_insert_at_cursor(gtk_text_view_get_buffer(GTK_TEXT_VIEW(s->body)), marker, -1);
    }
    push(layers, l);
    s->selected = len(layers) - 1;
    slide_sync_controls(s);
    studio_save(s);
}
static void image_response(GtkNativeDialog *n, int response, Studio *s) {
    if (response == GTK_RESPONSE_ACCEPT) {
        g_autoptr(GFile) f = gtk_file_chooser_get_file(GTK_FILE_CHOOSER(n));
        S(p) = g_file_get_path(f);
        S(out) = scratch("png");
        if (p)
            job(s->d->s, s->d, "png", out, (char *[]){p, "640", NULL}, insert_render);
    }
    g_object_unref(n);
}
static void image_select(W *w, Studio *s) {
    GtkFileChooserNative *n = gtk_file_chooser_native_new(
        "Embed image", GTK_WINDOW(s->d->s->win), GTK_FILE_CHOOSER_ACTION_OPEN, "Embed", "Cancel");
    gtk_native_dialog_set_modal(GTK_NATIVE_DIALOG(n), TRUE);
    ON(n, "response", image_response, s);
    gtk_native_dialog_show(GTK_NATIVE_DIALOG(n));
}
#include "adjustments.h"
#include "page_size.h"
#include "arrange.h"
#include "slide_data_editor.h"
#include "templates.h"
#include "equation.h"
static void transform_image(W *w, Studio *s) {
    J *layers = field(s->p, "layers");
    J *l = s->selected < 0 ? NULL : at(layers, s->selected);
    if (!l || integer(l, "type") != 4) {
        msg(s->d->s, "Select a picture on the page");
        return;
    }
    if (integer(l,"locked")) return;
    remember_state(s);
    const char *t = gtk_widget_get_tooltip_text(w);
    if (EQ(t, "Rotate")) {
        double width = val(l, "w"), height = val(l, "h");
        double scale = MIN(1., MIN(page_dimension(s->root,s->p,0) / height, page_dimension(s->root,s->p,1) / width));
        double nw = height * scale, nh = width * scale;
        setj(l, "x", jd(CLAMP(val(l, "x") + (width - nw) / 2, 0, page_dimension(s->root,s->p,0) - nw)));
        setj(l, "y", jd(CLAMP(val(l, "y") + (height - nh) / 2, 0, page_dimension(s->root,s->p,1) - nh)));
        setj(l, "w", jd(MAX(nw, 1)));
        setj(l, "h", jd(MAX(nh, 1)));
    }
    const char *k = EQ(t, "Rotate") ? "rotation" : EQ(t, "Flip") ? "flip" : "fade";
    setj(l, k, jd((integer(l, k) + 1) % (EQ(k, "rotation") ? 4 : 2)));
    studio_save(s);
}
static void layer_add(W *w, Studio *s) {
    J *layers = field(s->p, "layers");
    if (len(layers) >= 64)
        return;
    int type = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "type"));
    if (strlen(TXT(s->input)) > 4096) {
        msg(s->d->s, "Text object exceeds 4096 bytes");
        return;
    }
    if (type >= 2 && !*TXT(s->input)) {
        gtk_widget_grab_focus(s->input);
        return;
    }
    remember_state(s);
    J *l = json_object_new_object();
    setj(l, "type", jd(type));
    setj(l, "text", js(TXT(s->input)));
    setj(l, "x", jd(85));
    setj(l, "y", jd(315));
    setj(l, "w", jd(type == 1 ? 110 : 230));
    setj(l, "h", jd(type == 1 ? 110 : 50));
    push(layers, l);
    s->selected = len(layers) - 1;
    slide_sync_controls(s);
    studio_save(s);
    if (type == 3)
        msg(s->d->s, "Visual signature only • no certificate or verification");
}
static void update_slide_text(W *w, Studio *s) {
    J *l = s->selected < 0 ? NULL : at(field(s->p, "layers"), s->selected);
    if (!l || (integer(l, "type") != 2 && integer(l, "type") != 3 && integer(l,"type") != 6)) {
        msg(s->d->s, "Select a text object first");
        return;
    }
    if (field(l,"tableCols") || integer(l,"barChart")) {
        msg(s->d->s,"Use Table or Chart to edit selected data");
        return;
    }
    if (strlen(TXT(s->input)) > 4096) {
        msg(s->d->s, "Text object exceeds 4096 bytes");
        return;
    }
    if (integer(l,"locked")) return;
    remember_state(s);
    setj(l, "text", js(TXT(s->input)));
    studio_save(s);
}
static void guide_toggle(W *w, Studio *s) {
    if (s->kind == SHEET) return;
    gboolean vertical = EQ(gtk_widget_get_tooltip_text(w), "Vertical guide");
    const char *key = vertical ? "guideX" : "guideY";
    remember_state(s);
    if (field(s->p, key)) json_object_object_del(s->p, key);
    else setj(s->p, key, jd(page_dimension(s->root, s->p, !vertical) / 2));
    studio_save(s);
    gtk_widget_queue_draw(s->area);
}
static void align_object(W *w, Studio *s) {
    if (s->selected < 0)
        return;
    J *l = at(field(s->p, "layers"), s->selected);
    if (integer(l,"locked")) return;
    remember_state(s);
    gboolean x = EQ(gtk_widget_get_tooltip_text(w), "Center horizontally");
    setj(l, x ? "x" : "y", jd((page_dimension(s->root,s->p,!x) - val(l, x ? "w" : "h")) / 2));
    studio_save(s);
}
static void layer_order(W *w, Studio *s) {
    J *a = field(s->p, "layers");
    int i = s->selected, j = i + (EQ(gtk_widget_get_tooltip_text(w), "Raise object") ? 1 : -1);
    if (i < 0 || j < 0 || j >= (int)len(a))
        return;
    if (integer(at(a,i),"locked") || integer(at(a,j),"locked")) return;
    remember_state(s);
    J *x = json_object_get(at(a, i)), *y = json_object_get(at(a, j));
    json_object_array_put_idx(a, i, y);
    json_object_array_put_idx(a, j, x);
    s->selected = j;
    studio_save(s);
}
static void layer_delete(W *w, Studio *s) {
    if (s->selected < 0)
        return;
    J *layer = at(field(s->p, "layers"), s->selected);
    if (integer(layer,"locked")) return;
    remember_state(s);
    if (integer(layer, "inline")) {
        S(marker) = F("[[image:%d]]", integer(layer, "inline"));
        g_autoptr(GString) body = g_string_new(str(s->p, "body"));
        g_string_replace(body, marker, "", 0);
        gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(s->body)), body->str, -1);
    }
    json_object_array_del_idx(field(s->p, "layers"), s->selected, 1);
    s->selected = -1;
    slide_sync_controls(s);
    studio_save(s);
}
static void page_pick(Studio *s, double x, double y, gboolean extend) {
    PageCaret caret = {.picking = TRUE, .distance = G_MAXDOUBLE, .x = x, .y = y};
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
    cairo_t *c = cairo_create(surface);
    page_layout(c, s->root, s->index, s->part, -1, &caret);
    cairo_destroy(c);
    cairo_surface_destroy(surface);
    if (caret.distance > 20)
        return;
    GtkTextView *view = GTK_TEXT_VIEW(s->body);
    GtkTextBuffer *buffer = gtk_text_view_get_buffer(view);
    GtkTextIter iter;
    gtk_text_buffer_get_iter_at_line_index(buffer, &iter, caret.row,
                                          *str(s->p, "body") ? caret.byte : 0);
    if (extend)
        gtk_text_buffer_move_mark(buffer, gtk_text_buffer_get_insert(buffer), &iter);
    else
        gtk_text_buffer_place_cursor(buffer, &iter);
    gtk_widget_grab_focus(s->body);
    gtk_text_view_scroll_mark_onscreen(view, gtk_text_buffer_get_insert(buffer));
    gtk_widget_queue_draw(s->area);
    s->selecting_text = TRUE;
}
// Snap a moving object edge or centre to the page and other object edges or centres.
static double snap_axis(Studio *s, J *l, double pos, int axis, double *guide) {
    double size = val(l, axis ? "h" : "w");
    double page = page_dimension(s->root, s->p, axis);
    double best = pos, dist = 6., hit = -1;
    double anchors[3] = {pos, pos + size / 2, pos + size};
    J *layers = field(s->p, "layers");
    for (size_t i = 0; i <= len(layers); i++) {
        double cand[3];
        int n = 0;
        if (i == len(layers)) {
            cand[0] = 0; cand[1] = page / 2; cand[2] = page; n = 3;
        } else if (i < len(layers)) {
            J *o = at(layers, i);
            if (o == l || in_group(l, o) || integer(o, "inline"))
                continue;
            double p = val(o, axis ? "y" : "x"), e = val(o, axis ? "h" : "w");
            cand[0] = p; cand[1] = p + e / 2; cand[2] = p + e; n = 3;
        }
        for (int c = 0; c < n; c++)
            for (int a = 0; a < 3; a++) {
                double d = fabs(anchors[a] - cand[c]);
                if (d < dist) {
                    dist = d;
                    best = pos + (cand[c] - anchors[a]);
                    hit = cand[c];
                }
            }
    }
    if (field(s->p, axis ? "guideY" : "guideX")) {
        double cand = val(s->p, axis ? "guideY" : "guideX");
        for (int a = 0; a < 3; a++) {
            double d = fabs(anchors[a] - cand);
            if (d < dist) {
                dist = d;
                best = pos + (cand - anchors[a]);
                hit = cand;
            }
        }
    }
    *guide = hit;
    return best;
}
static void grab_layer(GtkGestureDrag *g, double x, double y, Studio *s) {
    s->selecting_text = FALSE;
    s->dragging_guide = 0;
    s->guide_x = s->guide_y = -1;
    if (s->present || (s->part && s->kind != DOCUMENT) || !s->scale)
        return;
    slide_stop(s->area);
    x = (x - s->x0) / s->scale;
    y = (y - s->y0) / s->scale;
    s->selected = -1;
    J *a = field(s->p, "layers");
    for (int i = s->part ? -1 : (int)len(a) - 1; i >= 0; i--) {
        J *l = at(a, i);
        if (integer(l, "inline"))
            continue;
        double u = x - val(l, "x"), v = y - val(l, "y");
        if (u >= 0 && v >= 0 && u <= val(l, "w") + 9 && v <= val(l, "h") + 9) {
            s->selected = i;
            if ((s->kind == SLIDES || s->kind == ART) && (integer(l, "type") == 2 || integer(l, "type") == 3 || integer(l,"type")==6))
                gtk_editable_set_text(GTK_EDITABLE(s->input), str(l, "text"));
            s->resizing = u >= val(l, "w") - 12 && v >= val(l, "h") - 12;
            s->ox = val(l, s->resizing ? "w" : "x");
            s->oy = val(l, s->resizing ? "h" : "y");
            remember_state(s);
            break;
        }
    }
    if (s->selected < 0 && !s->present) {
        double tol = 6. / MAX(.05, s->scale);
        if (field(s->p, "guideX") && fabs(x - val(s->p, "guideX")) <= tol) {
            s->dragging_guide = 1;
            s->ox = val(s->p, "guideX");
            remember_state(s);
        } else if (field(s->p, "guideY") && fabs(y - val(s->p, "guideY")) <= tol) {
            s->dragging_guide = 2;
            s->oy = val(s->p, "guideY");
            remember_state(s);
        }
    }
    slide_sync_controls(s);
    if (s->kind == DOCUMENT && s->selected < 0 && !s->dragging_guide) {
        s->ox = x;
        s->oy = y;
        page_pick(s, x, y, FALSE);
    }
    gtk_widget_queue_draw(s->area);
}
static void move_layer(GtkGestureDrag *g, double dx, double dy, Studio *s) {
    if (s->selecting_text && s->scale && !s->present) {
        page_pick(s, s->ox + dx / s->scale, s->oy + dy / s->scale, TRUE);
        return;
    }
    if (s->dragging_guide && s->scale && !s->present) {
        if (s->dragging_guide == 1)
            setj(s->p, "guideX", jd(round(CLAMP(s->ox + dx / s->scale, 0, page_dimension(s->root, s->p, 0)))));
        else
            setj(s->p, "guideY", jd(round(CLAMP(s->oy + dy / s->scale, 0, page_dimension(s->root, s->p, 1)))));
        gtk_widget_queue_draw(s->area);
        return;
    }
    if (s->selected < 0 || s->present || !s->scale)
        return;
    J *l = at(field(s->p, "layers"), s->selected);
    if (!l || integer(l,"locked"))
        return;
    double x = s->ox + dx / s->scale, y = s->oy + dy / s->scale;
    int snap=integer(s->p,"gridStep");
    if (snap>0) {x=round(x/snap)*snap; y=round(y/snap)*snap;}
    s->guide_x = s->guide_y = -1;
    if (!s->resizing && s->kind != SHEET) {
        x = snap_axis(s, l, x, 0, &s->guide_x);
        y = snap_axis(s, l, y, 1, &s->guide_y);
    }
    if (s->resizing) {
        double nw = CLAMP(x, 24, 1600), nh = CLAMP(y, 12, 1600);
        if (str(l,"group") && *str(l,"group"))
            group_transform(s,l,val(l,"x"),val(l,"y"),nw,nh);
        else {
            setj(l, "w", jd(nw));
            setj(l, "h", jd(nh));
        }
    } else if (str(l,"group") && *str(l,"group")) {
        group_move(s,l,x,y);
    } else {
        setj(l,"x",jd(CLAMP(x,0,page_dimension(s->root,s->p,0)-18)));
        setj(l,"y",jd(CLAMP(y,0,page_dimension(s->root,s->p,1)-16)));
    }
    gtk_widget_queue_draw(s->area);
}
static void end_layer(GtkGestureDrag *g, double dx, double dy, Studio *s) {
    s->dragging_guide = 0;
    if (s->guide_x >= 0 || s->guide_y >= 0) {
        s->guide_x = s->guide_y = -1;
        gtk_widget_queue_draw(s->area);
    }
    studio_save(s);
}
static W *author_text(Studio *s, int height) {
    W *w = gtk_text_view_new();
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(w), GTK_WRAP_WORD_CHAR);
    gtk_widget_set_size_request(w, -1, height);
    ON(gtk_text_view_get_buffer(GTK_TEXT_VIEW(w)), "changed", edit_body, s);
    return w;
}
static void studio_open(Shell *, const char *, J *, const char *);
static void recover_project(W *w, Studio *s) {
    S(data) = project_previous(s->d->path);
    if (!data) {
        msg(s->d->s, "No previous save yet");
        return;
    }
    S(key) = F("%s · Recovered %lld", s->d->path, (long long)g_get_real_time());
    studio_open(s->d->s, key, decode_project(data, strlen(data), expand_assets), NULL);
}
static void studio_open(Shell *shell, const char *k, J *root, const char *saved) {
    if (!root || !valid_project(root)) {
        if (root)
            json_object_put(root);
        msg(shell, "Unsupported or malformed PRISM project");
        return;
    }
    for (int i = 0; i < gtk_notebook_get_n_pages(GTK_NOTEBOOK(shell->tabs)); i++) {
        Doc *t =
            g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(shell->tabs), i)), "doc");
        if (EQ(t->path, k)) {
            json_object_put(root);
            gtk_notebook_set_current_page(GTK_NOTEBOOK(shell->tabs), i);
            page_view(shell, "Tabs");
            return;
        }
    }
    Studio *s = g_new0(Studio, 1);
    s->guide_x = s->guide_y = -1;
    s->saved = g_strdup(saved);
    s->root = root;
    s->pages = field(root, "pages");
    s->kind = integer(root, "kind");
    Doc *d = s->d = tab(shell, k, kinds[s->kind]);
    g_object_set_data_full(G_OBJECT(d->root), "studio", s, studio_free);
    W *r = d->bar;
    btn(r, "go-previous-symbolic", "Previous", page_command, s);
    APP(r, s->page = gtk_label_new("1"));
    btn(r, "go-next-symbolic", "Next", page_command, s);
    btn(r, "list-add-symbolic", "New page", page_command, s);
    btn(r, "edit-copy-symbolic", "Duplicate", page_command, s);
    btn(r, "list-remove-symbolic", "Remove page", page_command, s);
    btn(r, "go-up-symbolic", "Move earlier", page_command, s);
    btn(r, "go-down-symbolic", "Move later", page_command, s);
    APP(r, wide(label("")));
    btn(r, "edit-undo-symbolic", "Undo", studio_history, s);
    btn(r, "edit-redo-symbolic", "Redo", studio_history, s);
    if (s->kind == SLIDES)
        btn(r, "dialog-information-symbolic", "Presenter notes", presenter_open, s);
    if (s->kind != SHEET)
        btn(r, "view-fullscreen-symbolic", "Present", toggle_present, s);
    btn(r, "document-revert-symbolic", "Open previous save as a new project", recover_project, s);
    btn(r, NULL, "Export", studio_export, s);
    W *main = box(0, 9);
    APP(d->root, grow(main));
    s->area = gtk_drawing_area_new();
    if (s->kind == SLIDES) {
        ON(s->area, "unmap", slide_unmap, NULL);
        g_signal_connect_object(gtk_widget_get_settings(s->area), "notify::gtk-enable-animations",
                                G_CALLBACK(slide_settings_changed), s->area, 0);
    }
    cl(s->area, "paper");
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(s->area), preview_draw, s, NULL);
    GtkGesture *g = gtk_gesture_drag_new();
    ON(g, "drag-begin", grab_layer, s);
    ON(g, "drag-update", move_layer, s);
    ON(g, "drag-end", end_layer, s);
    gtk_widget_add_controller(s->area, GTK_EVENT_CONTROLLER(g));
    W *sidebar = pad(box(1, 9), 10);
    d->editor = s->editor = cl(cl(scroll(sidebar), "glass"), "compose");
    gtk_widget_set_hexpand(s->editor, FALSE);
    gtk_widget_set_size_request(s->editor, 305, -1);
    APP(main, wide(s->area));
    APP(main, s->editor);
    APP(sidebar, title(kinds[s->kind], "title"));
    W *choices = box(0, 6);
    APP(sidebar, choices);
    s->layout = gtk_drop_down_new_from_strings(layouts);
    s->paper = gtk_drop_down_new_from_strings(papers);
    s->face = gtk_drop_down_new_from_strings(fonts);
    APP(choices, wide(s->layout));
    APP(choices, wide(s->paper));
    APP(sidebar, s->face);
    if (s->kind==DOCUMENT || s->kind==ART)
        btn(sidebar,NULL,"Page size and margins",page_size_dialog,s);
    if (s->kind!=SHEET)
        btn(sidebar,NULL,"Save as template",save_template_dialog,s);
    ON(s->layout, "notify::selected", option, s);
    ON(s->paper, "notify::selected", option, s);
    ON(s->face, "notify::selected", option, s);
    if (s->kind == SLIDES) {
        APP(sidebar, s->slide_layout = gtk_drop_down_new_from_strings(
            (const char *[]){"Free flow", "Centered title", "Title and content", "Side by side", NULL}));
        gtk_widget_set_tooltip_text(s->slide_layout, "Presets use the first line as the title");
        ON(s->slide_layout, "notify::selected", option, s);
        W *strip = gtk_expander_new("Slides");
        APP(sidebar, strip);
        W *list = box(1, 4);
        W *scrollbox = scroll(list);
        gtk_widget_set_size_request(scrollbox, -1, 260);
        gtk_expander_set_child(GTK_EXPANDER(strip), scrollbox);
        s->slide_list = list;
        W *effects = gtk_expander_new("Presentation effects");
        W *settings = box(1, 5);
        gtk_expander_set_child(GTK_EXPANDER(effects), settings);
        APP(sidebar, effects);
        APP(settings, s->slide_transition = gtk_drop_down_new_from_strings(
            (const char *[]){"No transition", "Dissolve", "Push", "Wipe", "Zoom", NULL}));
        APP(settings, s->slide_entrance = gtk_drop_down_new_from_strings(
            (const char *[]){"Still objects", "Fade in objects", "Rise into place", NULL}));
        ON(s->slide_transition, "notify::selected", option, s);
        ON(s->slide_entrance, "notify::selected", option, s);
        APP(settings, label("Selected object"));
        APP(settings, s->object_effect = gtk_drop_down_new_from_strings(
            (const char *[]){"Use slide effect", "Still", "Fade", "Rise", NULL}));
        ON(s->object_effect, "notify::selected", option, s);
        W *delay = box(0, 5), *duration = box(0, 5);
        APP(settings, delay);
        APP(settings, duration);
        APP(delay, wide(label("Delay (ms)")));
        APP(duration, wide(label("Duration (ms)")));
        APP(delay, s->object_delay = gtk_spin_button_new_with_range(0, 5000, 50));
        APP(duration, s->object_duration = gtk_spin_button_new_with_range(0, 3000, 50));
        APP(settings, cl(label("0 duration follows motion speed"), "muted"));
        ON(s->object_delay, "value-changed", slide_timing, s);
        ON(s->object_duration, "value-changed", slide_timing, s);
        btn(settings, NULL, "Preview effects", slide_preview, s);
    }
    if (s->kind == DOCUMENT) {
        W *nav = box(0, 4);
        APP(sidebar, nav);
        wide(btn(nav, NULL, "Outline", show_outline, s));
        wide(btn(nav, NULL, "Insert table", insert_table, s));
        wide(btn(nav, NULL, "Insert equation", equation_dialog, s));
        W *details = gtk_expander_new("Margins, header and footer");
        APP(sidebar, details);
        W *b = box(1, 4);
        gtk_expander_set_child(GTK_EXPANDER(details), b);
        APP(b, s->margin = gtk_drop_down_new_from_strings(
                   (const char *[]){"Standard margins", "Narrow margins", "Wide margins", NULL}));
        ON(s->margin, "notify::selected", option, s);
        APP(b, s->header = entry("Page header"));
        APP(b, s->footer = entry("Page footer"));
        gtk_entry_set_max_length(GTK_ENTRY(s->header), 80);
        gtk_entry_set_max_length(GTK_ENTRY(s->footer), 80);
        ON(s->header, "changed", page_detail, s);
        ON(s->footer, "changed", page_detail, s);
    }
    W *style = box(0, 1);
    APP(sidebar, style);
    const char *codes[] = {"# ", "## ", "**", "//", "__", "~~", "- ", "[ ] ", NULL};
    const char *names[] = {"H1", "H2", "B", "I", "U", "S", "•", "☐"};
    for (int i = 0; codes[i]; i++) {
        W *w = btn(style, NULL, names[i], format_click, s);
        cl(w, "type-tool");
        g_object_set_data(G_OBJECT(w), "code", (void *)codes[i]);
    }
    if (s->kind == DOCUMENT) {
        W *palign = box(0, 1);
        APP(sidebar, palign);
        const char *acodes[] = {"^l ", "^c ", "^r ", "^j ", NULL};
        const char *anames[] = {"Left", "Center", "Right", "Justify"};
        for (int i = 0; acodes[i]; i++) {
            W *w = btn(palign, NULL, anames[i], format_click, s);
            cl(w, "type-tool");
            g_object_set_data(G_OBJECT(w), "code", (void *)acodes[i]);
        }
    }
    s->body = author_text(s, s->kind == SHEET ? 35 : 175);
    APP(sidebar, s->body);
    if (s->kind == DOCUMENT) {
        gtk_widget_set_tooltip_text(s->body, "Move picture markers with text. Click inside a marker to rotate, flip or fade its image.");
        ON(gtk_text_view_get_buffer(GTK_TEXT_VIEW(s->body)), "notify::cursor-position", inline_cursor, s);
    }
    s->notes = author_text(s, 72);
    W *notes = gtk_expander_new(s->kind == DOCUMENT ? "Page comment and source" : "Speaker notes");
    APP(sidebar, notes);
    if (s->kind == DOCUMENT) {
        W *review = box(1,4);
        gtk_expander_set_child(GTK_EXPANDER(notes),review);
        APP(review,scroll(s->notes));
        APP(review,s->source_url = entry("HTTPS source for this page"));
        gtk_entry_set_max_length(GTK_ENTRY(s->source_url),2048);
        ON(s->source_url,"changed",page_detail,s);
        btn(review,NULL,"Open source",open_reference,s);
    } else gtk_expander_set_child(GTK_EXPANDER(notes), s->notes);
    W *layers = box(1, 6);
    APP(sidebar, layers);
    APP(layers, title("Objects", "section"));
    APP(layers, s->input = entry("Label or signature text"));
    gtk_entry_set_max_length(GTK_ENTRY(s->input), s->kind == DOCUMENT ? 220 : 4096);
    if (s->kind == SLIDES || s->kind == ART) {
        btn(layers, NULL, "Update selected text", update_slide_text, s);
        ON(s->input, "activate", update_slide_text, s);
    }
    if (s->kind == SLIDES) {
        W *data = box(0,2);
        APP(layers,data);
        btn(data,NULL,"Table",slide_data_editor,s);
        btn(data,NULL,"Chart",slide_data_editor,s);
        btn(data,NULL,"Shape",vector_editor,s);
        btn(data,NULL,"Equation",equation_dialog,s);
    }
    if (s->kind!=SHEET) {
        arrange_tools(layers,s);
        W *guides = box(0, 2);
        APP(layers, guides);
        btn(guides, NULL, "V guide", guide_toggle, s);
        gtk_widget_set_tooltip_text(gtk_widget_get_last_child(guides), "Vertical guide");
        btn(guides, NULL, "H guide", guide_toggle, s);
        gtk_widget_set_tooltip_text(gtk_widget_get_last_child(guides), "Horizontal guide");
    }
    W *effects = box(0,2);
    APP(layers,effects);
    btn(effects,NULL,"Adjust picture",adjust_picture,s);
    if (s->kind == ART) btn(layers,NULL,"Shape",vector_editor,s);
    if (s->kind == ART || s->kind == SLIDES) btn(effects,NULL,"Lock / unlock",toggle_layer_lock,s);
    W *imagebar = box(0, 2);
    APP(layers, imagebar);
    btn(imagebar, NULL, "Image", image_select, s);
    btn(imagebar, NULL, "Rotate", transform_image, s);
    btn(imagebar, NULL, "Flip", transform_image, s);
    btn(imagebar, NULL, "Fade", transform_image, s);
    W *tools = box(0, 2);
    APP(layers, tools);
    for (int i = 0; i < 4; i++) {
        W *w = btn(i == 3 ? layers : tools, NULL,
                   ((const char *[]){"Box", "Ellipse", "Text", "Visual signature"})[i], layer_add, s);
        g_object_set_data(G_OBJECT(w), "type", GINT_TO_POINTER(i));
    }
    btn(tools, "go-down-symbolic", "Lower object", layer_order, s);
    btn(tools, "go-up-symbolic", "Raise object", layer_order, s);
    W *align = box(0, 2);
    APP(layers, align);
    btn(align, NULL, "Center horizontally", align_object, s);
    btn(align, NULL, "Center vertically", align_object, s);
    btn(tools, "edit-delete-symbolic", "Remove selected", layer_delete, s);
    if (s->kind == SHEET) {
        APP(main, wide(sheet_ui(s)));
        gtk_widget_hide(s->area);
        gtk_widget_hide(layers);
        gtk_widget_hide(style);
        gtk_widget_hide(notes);
        gtk_widget_hide(s->face);
        gtk_widget_set_visible(s->editor, FALSE);
    } else if (s->kind == ART)
        gtk_widget_hide(notes);
    studio_load(s);
    if (!d->dirty)
        msg(shell, s->kind == SHEET
                       ? "Jump to any address   •   Shift + arrows to select   •   F2 to edit   •   Local autosave"
                       : s->kind == DOCUMENT ? "Click text on the page to edit   •   Drag to select   •   Ctrl+B for bold"
                       : "Local autosave   •   Drag objects to move, bottom right to resize   •   "
                         "Ctrl+B for bold");
}
static void new_project(W *w, Shell *shell) {
    W *b = gtk_widget_get_parent(w);
    W *name = CHILD(b), *mode = NEXT(name), *theme = NEXT(mode);
    int kind = gtk_drop_down_get_selected(GTK_DROP_DOWN(mode)),
        t = gtk_drop_down_get_selected(GTK_DROP_DOWN(theme));
    if (!*TXT(name) || strchr(TXT(name), '/'))
        return;
    S(k) = F("Project:%s", TXT(name));
    S(old) = get(k, NULL);
    if (old) {
        W *hint = g_object_get_data(G_OBJECT(w), "hint");
        if (hint)
            gtk_label_set_text(GTK_LABEL(hint), "Name already exists");
        return;
    }
    const char *saved = g_object_get_data(G_OBJECT(w), "template");
    J *root = NULL;
    if (saved && *saved) {
        S(tname) = g_strdup(saved);
        root = template_load(tname);
        if (!root) {
            msg(shell, "Saved template is unavailable");
            return;
        }
    } else {
        root = project(kind, (int[]){0, 2, 4, 1}[kind], starters[t],
                       kind == SLIDES ? 3
                       : kind == ART  ? 2
                       : t == 12      ? 5
                                     : 0);
    }
    dismiss(w);
    studio_open(shell, k, root, NULL);
}
static void create_template_chosen(W *drop, GParamSpec *spec, W *create) {
    guint i = gtk_drop_down_get_selected(GTK_DROP_DOWN(drop));
    const char *value = NULL;
    if (i != GTK_INVALID_LIST_POSITION && i > 0)
        value = gtk_string_list_get_string(
            GTK_STRING_LIST(gtk_drop_down_get_model(GTK_DROP_DOWN(drop))), i);
    g_object_set_data_full(G_OBJECT(create), "template",
                           value ? g_strdup(value + 7) : NULL, g_free);
}
static void create_menu(Shell *shell) {
    W *b = dialog(shell, "PRISM Create", 425, 360);
    W *name = entry("Project name");
    APP(b, name);
    gtk_entry_set_max_length(GTK_ENTRY(name), 90);
    APP(b, gtk_drop_down_new_from_strings(kinds));
    APP(b, gtk_drop_down_new_from_strings(templates));
    g_autoptr(GPtrArray) names = template_names();
    g_autoptr(GPtrArray) choices = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(choices, g_strdup("No saved template"));
    for (guint i = 0; i < names->len; i++)
        g_ptr_array_add(choices, g_strdup_printf("Saved: %s", (char *)names->pdata[i]));
    g_ptr_array_add(choices, NULL);
    W *saved = gtk_drop_down_new_from_strings((const char **)choices->pdata);
    APP(b, cl(label("Saved template (optional)"), "muted"));
    APP(b, saved);
    W *hint = cl(label("Saved locally in Spaces. Export a copy at any time."), "mini");
    APP(b, hint);
    W *create = cl(btn(b, NULL, "Create", new_project, shell), "suggested-action");
    g_object_set_data(G_OBJECT(create), "hint", hint);
    ON(saved, "notify::selected", create_template_chosen, create);
    gtk_widget_grab_focus(name);
}
static void project_open(Shell *s, const char *p, const char *source) {
    if (g_str_has_prefix(p, "Project:")) {
        S(data) = get(p, "");
        studio_open(s, p, decode_project(data, strlen(data), expand_assets), data);
        return;
    }
    GStatBuf st;
    S(data) = NULL;
    gsize size = 0;
    int fd = g_open(p, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0);
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
        st.st_size > PROJECT_LIMIT) {
        if (fd >= 0)
            close(fd);
        msg(s, "Cannot read PRISM file (32 MiB limit)");
        return;
    }
    data = g_malloc(st.st_size + 1);
    while (size <= (gsize)st.st_size) {
        ssize_t n = read(fd, data + size, st.st_size + 1 - size);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        size += n;
    }
    close(fd);
    if (size != (gsize)st.st_size) {
        msg(s, "Project changed while reading");
        return;
    }
    data[size] = 0;
    S(name) = g_path_get_basename(source);
    S(k) = F("Project:%s · %lld", name, (long long)g_get_real_time());
    studio_open(s, k, parse_project(data, size), NULL);
}

static void design_copy(W *w, Doc *d) {
    Flow *f = d->flow;
    if (f && f->columns) {
        flow_switch(d, 0);
        msg(d->s, "Single page restored • choose Design again when ready");
        return;
    }
    GdkPaintable *p = GDK_PAINTABLE(d->original);
    if (!GDK_IS_TEXTURE(p)) {
        msg(d->s, "Wait for the page to render");
        return;
    }
    int layout = gdk_texture_get_width(GDK_TEXTURE(p)) > gdk_texture_get_height(GDK_TEXTURE(p)) ? 2 : 0;
    J *l = image_object(GDK_TEXTURE(p), d->ink, layout, TRUE);
    if (!l)
        return;
    J *root = project(ART, layout, "", 0);
    push(field(at(field(root, "pages"), 0), "layers"), l);
    S(name) = g_path_get_basename(d->path);
    S(k) = F("Project:%s · %d · %lld", name, d->number, (long long)g_get_real_time());
    studio_open(d->s, k, root, NULL);
    if (!current(d->s)->dirty)
        msg(d->s, "Raster copy with ink • original intact • visual marks only, no secure redaction");
}
