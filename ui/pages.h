#include "annotated_pdf.h"
#include "page_links.h"
#include "pdf_pro.h"
static void jump(W *w, Doc *d) {
    int page = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "number"));
    Flow *f = d->flow;
    if (f && f->columns) flow_jump(f, page);
    else { d->number = page; render(d); }
}
static void move_row(W *w, Doc *d) {
    W *r = gtk_widget_get_parent(w);
    W *prev = gtk_widget_get_prev_sibling(r);
    if (EQ(gtk_widget_get_tooltip_text(w), "Move up")) {
        if (prev)
            gtk_box_reorder_child_after(GTK_BOX(d->list), r, gtk_widget_get_prev_sibling(prev));
    } else if (NEXT(r))
        gtk_box_reorder_child_after(GTK_BOX(d->list), r, NEXT(r));
}
static void pages_all(W *w, Doc *d) {
    if (!*TXT(d->export)) { gtk_widget_grab_focus(d->export); return; }
    job(d->s,NULL,"pages",TXT(d->export),(char *[]){d->pdf,"1-z",NULL},NULL);
}
static void page_export(W *w, Doc *d) {
    GString *order = g_string_new(NULL);
    for (W *r = CHILD(d->list); r; r = NEXT(r))
        if (gtk_check_button_get_active(GTK_CHECK_BUTTON(CHILD(r))))
            g_string_append_printf(order, "%s%d", order->len ? "," : "",
                                   GPOINTER_TO_INT(g_object_get_data(G_OBJECT(r), "number")));
    if (order->len && *TXT(d->export))
        job(d->s, NULL, "pages", TXT(d->export), (char *[]){d->pdf, order->str, NULL}, NULL);
    else
        msg(d->s, "Select pages and enter a new PDF path");
    g_string_free(order, TRUE);
}
static void mini_ready(Doc *d, const char *p) {
    const char *k = strrchr(p, '/');
    if (k && d->list) {
        for (W *r = CHILD(d->list); r; r = NEXT(r))
            if (EQ(g_object_get_data(G_OBJECT(r), "key"), k)) {
                W *pic = CHILD(NEXT(CHILD(r)));
                gtk_picture_set_filename(GTK_PICTURE(pic), p);
                break;
            }
    }
    g_unlink(p);
}
static void print_pdf_done(GObject *source, GAsyncResult *result, gpointer data) {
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
    g_weak_ref_clear(parent);
    g_free(parent);
}
static void print_pdf(W *w, Doc *d) {
    if (!d->pdf) return;
    g_autoptr(GFile) file = g_file_new_for_path(d->pdf);
    GtkPrintDialog *print = gtk_print_dialog_new();
    GWeakRef *parent = g_new0(GWeakRef, 1);
    g_weak_ref_init(parent, d->s->win);
    gtk_print_dialog_print_file(print, GTK_WINDOW(d->s->win), NULL, file, NULL, print_pdf_done, parent);
    g_object_unref(print);
}

static void pages_batch(Doc *d, int start);
static void pages_batch_button(W *w, Doc *d) {
    int start=GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w),"start"));
    if (start>0) pages_batch(d,start);
}
static void pages_batch_entry(W *w, Doc *d) {
    char *end=NULL; long value=strtol(TXT(w),&end,10);
    if (!end || *end || value<1 || value>d->count) { msg(d->s,"Enter a valid page number"); return; }
    int page=(int)value;
    Flow *f=d->flow;
    if (f && f->columns) flow_jump(f,page); else { d->number=page; render(d); }
    pages_batch(d,(page-1)/12*12+1);
}
static void pages_batch(Doc *d, int start) {
    if (d->list) for (W *r=CHILD(d->list);r;r=NEXT(r)) {
        const char *key=g_object_get_data(G_OBJECT(r),"key");
        if (key) { S(path)=F("%s%s",temp,key); cancel_preview(path); }
    }
    S(destination)=d->export?g_strdup(TXT(d->export)):NULL;
    d->list=NULL; d->export=NULL;
    clear(d->strip);
    start=CLAMP(start,1,MAX(1,(d->count-1)/12*12+1));
    int end=MIN(start+11,d->count);
    W *navigation=box(0,3); APP(d->strip,navigation);
    W *prev=btn(navigation,"go-previous-symbolic","Previous page group",pages_batch_button,d);
    g_object_set_data(G_OBJECT(prev),"start",GINT_TO_POINTER(start-12));
    gtk_widget_set_sensitive(prev,start>1);
    S(t)=F("%d–%d / %d",start,end,d->count); APP(navigation,wide(cl(label(t),"section")));
    W *next=btn(navigation,"go-next-symbolic","Next page group",pages_batch_button,d);
    g_object_set_data(G_OBJECT(next),"start",GINT_TO_POINTER(start+12));
    gtk_widget_set_sensitive(next,end<d->count);
    W *direct=entry("Go to page · Enter"); APP(d->strip,direct); ON(direct,"activate",pages_batch_entry,d);
    APP(d->strip,cl(label("Selection applies to this group"),"mini"));
    d->list = box(1, 5);
    W *sc = scroll(d->list);
    gtk_widget_set_size_request(sc, 202, -1);
    APP(d->strip, sc);
    for (int n = start; n <= end; n++) {
        W *r = box(0, 3);
        APP(d->list, r);
        S(text) = F("%d", n);
        W *check = gtk_check_button_new_with_label(text);
        gtk_check_button_set_active(GTK_CHECK_BUTTON(check), TRUE);
        APP(r, check);
        W *go = btn(r, NULL, "View", jump, d);
        W *pic = gtk_picture_new();
        gtk_widget_set_size_request(pic, 62, 72);
        gtk_button_set_child(GTK_BUTTON(go), pic);
        g_object_set_data(G_OBJECT(go), "number", GINT_TO_POINTER(n));
        g_object_set_data(G_OBJECT(r), "number", GINT_TO_POINTER(n));
        btn(r, "go-up-symbolic", "Move up", move_row, d);
        btn(r, "go-down-symbolic", "Move down", move_row, d);
        S(out) = scratch("png");
        g_object_set_data_full(G_OBJECT(r), "key", g_strdup(strrchr(out, '/')), g_free);
        job(d->s, d, "mini", out, (char *[]){d->pdf, text, NULL}, mini_ready);
    }
    d->export = entry("New PDF path");
    if (destination) gtk_editable_set_text(GTK_EDITABLE(d->export),destination);
    APP(d->strip, d->export);
    btn(d->strip, NULL, "Export checked pages", page_export, d);
    W *marked = btn(d->strip,NULL,"Export PDF with ink",export_marked,d);
    gtk_widget_set_tooltip_text(marked,"All pages · flatten visible annotations into a new PDF. Links, forms and signatures are not preserved.");
    btn(d->strip, NULL, "Print PDF without local ink…", print_pdf, d);
    btn(d->strip,NULL,"PDF Studio Pro…",pdf_pro_open,d);
    btn(d->strip,NULL,"Page links",show_page_links,d);
    if (EQ(d->kind,"Office")) btn(d->strip,NULL,"Export entire preview PDF",pages_all,d);
}
static void pages_toggle(W *w, Doc *d) {
    if (!d->pdf) return;
    if (gtk_widget_get_visible(d->strip)) { gtk_widget_hide(d->strip); return; }
    if (!d->count) {
        S(count)=scratch("count");
        job(d->s,d,"geometry",count,(char *[]){d->pdf,NULL},page_count);
        msg(d->s,"Counting pages • try again when ready"); return;
    }
    gtk_widget_show(d->strip);
    pages_batch(d,(d->number-1)/12*12+1);
}
static void page_count(Doc *d, const char *p) {
    S(n) = NULL;
    if (g_file_get_contents(p, &n, NULL, NULL)) {
        d->count = CLAMP(atoi(n), 0, 1000000);
        Flow *f = d->flow;
        if (f && d->count) {
            // Geometry lines are optional, count-only callers remain supported.
            const char *line = strchr(n, '\n');
            if (line && line[1]) {
                g_free(f->ratios);
                f->ratio_count = MIN(d->count, 100000);
                f->ratios = g_new0(double, f->ratio_count);
                while (line && *++line) {
                    char *next; long page = strtol(line, &next, 10);
                    const char *start = next; double width = g_ascii_strtod(start, &next);
                    gboolean got_width = next != start;
                    start = next; double height = g_ascii_strtod(start, &next);
                    if (got_width && next != start && page > 0 && page <= f->ratio_count &&
                        isfinite(width) && isfinite(height) && width > 0 && height > 0)
                        f->ratios[page - 1] = width / height;
                    line = strchr(line, '\n');
                }
                f->requested_page=MAX(1,d->number);
                g_clear_pointer(&f->offsets, g_free);
                gtk_widget_queue_draw(f->area);
                flow_schedule(f);
            }
        }
        if (d->count && d->number > d->count) { d->number = 1; render(d); }
        S(t) = F("%d / %d", d->number, d->count);
        gtk_label_set_text(GTK_LABEL(d->page), t);
        if (current(d->s) == d)
            gtk_label_set_text(GTK_LABEL(d->s->folio), t);
    }
    g_unlink(p);
    flow_default(d);
}
static void formatted(Doc *d, const char *p) {
    S(text) = NULL;
    if (g_file_get_contents(p, &text, NULL, NULL)) {
        if (!gtk_text_view_get_editable(GTK_TEXT_VIEW(d->view))) {
            msg(d->s, "Editor changed • format again");
        } else {
            gtk_text_buffer_begin_user_action(buffer(d));
            GtkTextIter a, b;
            gtk_text_buffer_get_bounds(buffer(d), &a, &b);
            gtk_text_buffer_delete(buffer(d), &a, &b);
            gtk_text_buffer_insert(buffer(d), &a, text, -1);
            gtk_text_buffer_end_user_action(buffer(d));
            msg(d->s, "Valid JSON • review before saving");
        }
    }
    g_unlink(p);
}
static void format_buffer(W *w, Doc *d) {
    S(t) = content(d);
    S(input) = scratch("json");
    S(out) = scratch("json");
    if (g_file_set_contents(input, t, -1, NULL)) {
        d->serial = ++sequence;
        job(d->s, d, "format-json", out, (char *[]){input, NULL}, formatted);
    }
}
static void markdown(W *w, Doc *d) {
    S(t) = content(d);
    g_auto(GStrv) rows = g_strsplit(t, "\n", 10000);
    GString *m = g_string_new(NULL);
    for (char **i = rows; *i; i++) {
        const char *p = *i;
        int level = 0;
        while (*p == '#' && level < 6) {
            p++;
            level++;
        }
        if (*p != ' ') {
            level = 0;
            p = *i;
        }
        S(escaped) = g_markup_escape_text(p, -1);
        if (level)
            g_string_append_printf(m, "<span size='%s' weight='bold'>%s</span>\n",
                                   level == 1 ? "xx-large" : "large", escaped);
        else if (g_str_has_prefix(escaped, "- "))
            g_string_append_printf(m, "  •  %s\n", escaped + 2);
        else {
            g_auto(GStrv) parts = g_strsplit(escaped, "**", -1);
            for (int j = 0; parts[j]; j++) {
                if (j % 2 && parts[j + 1])
                    g_string_append_printf(m, "<b>%s</b>", parts[j]);
                else
                    g_string_append(m, parts[j]);
            }
            g_string_append_c(m, '\n');
        }
    }
    W *b = dialog(d->s, "Reading preview", 640, 550);
    W *l = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(l), m->str);
    gtk_label_set_selectable(GTK_LABEL(l), TRUE);
    gtk_label_set_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_label_set_yalign(GTK_LABEL(l), 0);
    APP(b, scroll(pad(l, 20)));
    g_string_free(m, TRUE);
}
