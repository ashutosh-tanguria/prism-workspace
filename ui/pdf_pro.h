// PDF Studio Pro dialog: watermark, page numbers, metadata, AES-256 protect/unlock.
// Passwords and metadata are staged in private 0600 temp files and never passed on argv.
#include <fcntl.h>
#include <glib/gstdio.h>
#include <unistd.h>
static gboolean pdf_pro_write_private(const char *path, const char *data) {
    int fd = g_open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) return FALSE;
    size_t len = strlen(data), off = 0;
    gboolean ok = TRUE;
    while (off < len) {
        ssize_t n = write(fd, data + off, len - off);
        if (n <= 0) { ok = FALSE; break; }
        off += (size_t)n;
    }
    if (close(fd) != 0) ok = FALSE;
    if (!ok) g_unlink(path);
    return ok;
}
static void pdf_pro_run_wm(W *w, Doc *d) {
    W *box = gtk_widget_get_parent(w);
    W *text_w = g_object_get_data(G_OBJECT(box), "wm_text");
    W *op_w = g_object_get_data(G_OBJECT(box), "wm_opacity");
    W *out_w = g_object_get_data(G_OBJECT(box), "out");
    const char *text = TXT(text_w), *dest = TXT(out_w);
    if (!*text || !*dest) { msg(d->s, "Enter watermark text and new PDF path"); return; }
    S(op) = F("%d", (int)CLAMP(atoi(TXT(op_w)) > 0 ? atoi(TXT(op_w)) : 18, 5, 100));
    job(d->s, NULL, "watermark", dest, (char *[]){d->pdf, (char *)text, op, NULL}, NULL);
}
static void pdf_pro_run_pn(W *w, Doc *d) {
    W *box = gtk_widget_get_parent(w);
    W *pos_w = g_object_get_data(G_OBJECT(box), "pn_pos");
    W *prefix_w = g_object_get_data(G_OBJECT(box), "pn_prefix");
    W *out_w = g_object_get_data(G_OBJECT(box), "out");
    const char *dest = TXT(out_w);
    if (!*dest) { msg(d->s, "Enter a new PDF path"); return; }
    const char *pos = *TXT(pos_w) ? TXT(pos_w) : "bottom-center";
    S(spec) = F("%s:1:%s", pos, TXT(prefix_w));
    job(d->s, NULL, "page-numbers", dest, (char *[]){d->pdf, spec, NULL}, NULL);
}
static void pdf_pro_run_meta(W *w, Doc *d) {
    W *box = gtk_widget_get_parent(w);
    W *title_w = g_object_get_data(G_OBJECT(box), "m_title");
    W *author_w = g_object_get_data(G_OBJECT(box), "m_author");
    W *subj_w = g_object_get_data(G_OBJECT(box), "m_subject");
    W *out_w = g_object_get_data(G_OBJECT(box), "out");
    const char *dest = TXT(out_w);
    if (!*dest) { msg(d->s, "Enter a new PDF path"); return; }
    J *obj = json_object_new_object();
    if (*TXT(title_w)) json_object_object_add(obj, "Title", json_object_new_string(TXT(title_w)));
    if (*TXT(author_w)) json_object_object_add(obj, "Author", json_object_new_string(TXT(author_w)));
    if (*TXT(subj_w)) json_object_object_add(obj, "Subject", json_object_new_string(TXT(subj_w)));
    S(meta) = scratch("json");
    gboolean saved = pdf_pro_write_private(meta, json_object_to_json_string(obj));
    json_object_put(obj);
    if (!saved) { msg(d->s, "Could not stage metadata"); return; }
    job(d->s, NULL, "metadata", dest, (char *[]){d->pdf, meta, NULL}, NULL);
}
static void pdf_pro_run_crypt(W *w, Doc *d, const char *op) {
    W *box = gtk_widget_get_parent(w);
    W *pw_w = g_object_get_data(G_OBJECT(box), "pw");
    W *out_w = g_object_get_data(G_OBJECT(box), "out");
    const char *pw = TXT(pw_w), *dest = TXT(out_w);
    if (!*pw || !*dest) { msg(d->s, "Enter a password and new PDF path"); return; }
    S(secret) = scratch("pw");
    if (!pdf_pro_write_private(secret, pw)) { msg(d->s, "Could not stage password"); return; }
    gtk_editable_set_text(GTK_EDITABLE(pw_w), "");
    job(d->s, NULL, op, dest, (char *[]){d->pdf, secret, NULL}, NULL);
}
static void pdf_pro_encrypt(W *w, Doc *d) { pdf_pro_run_crypt(w, d, "encrypt"); }
static void pdf_pro_decrypt(W *w, Doc *d) { pdf_pro_run_crypt(w, d, "decrypt"); }
#include "redaction_dialog.h"

static void certificate_report(Doc *d, const char *path) {
    S(report) = NULL;
    if (!g_file_get_contents(path, &report, NULL, NULL)) return;
    g_unlink(path);
    S(text) = g_utf8_make_valid(report, -1);
    W *panel = dialog(d->s, "Poppler certificate report", 720, 480);
    APP(panel, label("Check signature coverage and certificate trust separately. Online OCSP checks are off."));
    W *view = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), GTK_WRAP_WORD_CHAR);
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(view)), text, -1);
    APP(panel, scroll(view));
}
static void certificate_query(W *w, Doc *d) {
    S(path) = scratch("txt");
    const char *op = g_object_get_data(G_OBJECT(w), "op");
    job(d->s, d, op, path, (char *[]){d->pdf, NULL}, certificate_report);
    gtk_window_destroy(GTK_WINDOW(gtk_widget_get_root(w)));
}
static void certificate_sign(W *w, Doc *d) {
    W *b = gtk_widget_get_parent(w);
    W *name = g_object_get_data(G_OBJECT(b), "certificate");
    W *out = g_object_get_data(G_OBJECT(b), "out");
    if (!*TXT(name) || !*TXT(out)) { gtk_widget_grab_focus(*TXT(name) ? out : name); return; }
    job(d->s, NULL, "pdf-sign", TXT(out), (char *[]){d->pdf, (char *)TXT(name), NULL}, NULL);
    gtk_window_destroy(GTK_WINDOW(gtk_widget_get_root(w)));
}
static void pdf_pro_link(W *w, Doc *d) {
    W *box = gtk_widget_get_parent(w);
    W *out = g_object_get_data(G_OBJECT(box),"out");
    W *region = g_object_get_data(G_OBJECT(box),"region");
    W *target = g_object_get_data(G_OBJECT(box),"target");
    if (!*TXT(out) || !*TXT(region) || !*TXT(target)) {
        msg(d->s,"Provide an output path, region and destination");
        return;
    }
    job(d->s,NULL,"pdf-link",TXT(out),(char *[]){d->pdf,(char *)TXT(region),(char *)TXT(target),NULL},NULL);
}
static void pdf_pro_pick_done(GtkNativeDialog *n, int response, gpointer entry_w) {
    if (response == GTK_RESPONSE_ACCEPT) {
        g_autoptr(GListModel) list = gtk_file_chooser_get_files(GTK_FILE_CHOOSER(n));
        if (g_list_model_get_n_items(list) > 0) {
            g_autoptr(GFile) file = g_list_model_get_item(list, 0);
            S(p) = g_file_get_path(file);
            if (p) gtk_editable_set_text(GTK_EDITABLE(entry_w), p);
        }
    }
    g_object_unref(n);
}
static void pdf_pro_pick_image(W *w, Doc *d) {
    (void)d;
    W *box = gtk_widget_get_parent(w);
    W *img = g_object_get_data(G_OBJECT(box), "ov_image");
    GtkFileChooserNative *n = gtk_file_chooser_native_new(
        "Choose signature or image", GTK_WINDOW(gtk_widget_get_root(w)),
        GTK_FILE_CHOOSER_ACTION_OPEN, "Use image", "Cancel");
    gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(n), FALSE);
    ON(n, "response", pdf_pro_pick_done, img);
    gtk_native_dialog_show(GTK_NATIVE_DIALOG(n));
}
static void pdf_pro_run_overlay_text(W *w, Doc *d) {
    W *box = gtk_widget_get_parent(w);
    W *out_w = g_object_get_data(G_OBJECT(box), "out");
    W *text_w = g_object_get_data(G_OBJECT(box), "ov_text");
    if (!*TXT(out_w) || !*TXT(text_w)) { msg(d->s, "Enter an output path and overlay text or signature"); return; }
    const char *page = TXT(g_object_get_data(G_OBJECT(box), "ov_page"));
    const char *x = TXT(g_object_get_data(G_OBJECT(box), "ov_x"));
    const char *y = TXT(g_object_get_data(G_OBJECT(box), "ov_y"));
    const char *size = TXT(g_object_get_data(G_OBJECT(box), "ov_size"));
    const char *color = TXT(g_object_get_data(G_OBJECT(box), "ov_color"));
    const char *opacity = TXT(g_object_get_data(G_OBJECT(box), "ov_opacity"));
    const char *italic = TXT(g_object_get_data(G_OBJECT(box), "ov_italic"));
    job(d->s, NULL, "stamp-text", TXT(out_w), (char *[]){d->pdf, (char *)page, (char *)x, (char *)y,
        (char *)size, (char *)color, (char *)opacity, (char *)italic, (char *)TXT(text_w), NULL}, NULL);
}
static void pdf_pro_run_overlay_image(W *w, Doc *d) {
    W *box = gtk_widget_get_parent(w);
    W *out_w = g_object_get_data(G_OBJECT(box), "out");
    W *img_w = g_object_get_data(G_OBJECT(box), "ov_image");
    if (!*TXT(out_w) || !*TXT(img_w)) { msg(d->s, "Choose an output path and image or drawn signature"); return; }
    const char *page = TXT(g_object_get_data(G_OBJECT(box), "ov_page"));
    const char *x = TXT(g_object_get_data(G_OBJECT(box), "ov_x"));
    const char *y = TXT(g_object_get_data(G_OBJECT(box), "ov_y"));
    const char *w_pct = TXT(g_object_get_data(G_OBJECT(box), "ov_w"));
    const char *h_pct = TXT(g_object_get_data(G_OBJECT(box), "ov_h"));
    const char *opacity = TXT(g_object_get_data(G_OBJECT(box), "ov_opacity"));
    job(d->s, NULL, "stamp-image", TXT(out_w), (char *[]){d->pdf, (char *)page, (char *)x, (char *)y,
        (char *)w_pct, (char *)h_pct, (char *)opacity, (char *)TXT(img_w), NULL}, NULL);
}
static void pdf_pro_run_bg(W *w, Doc *d) {
    W *box = gtk_widget_get_parent(w);
    W *color_w = g_object_get_data(G_OBJECT(box), "bg_color");
    W *op_w = g_object_get_data(G_OBJECT(box), "bg_opacity");
    W *out_w = g_object_get_data(G_OBJECT(box), "out");
    if (!*TXT(out_w)) { msg(d->s, "Enter a new output PDF path"); return; }
    const char *color = *TXT(color_w) ? TXT(color_w) : "#FFFFFF";
    const char *op = *TXT(op_w) ? TXT(op_w) : "100";
    job(d->s, NULL, "background", TXT(out_w), (char *[]){d->pdf, (char *)color, (char *)op, NULL}, NULL);
}
static void pdf_pro_run_split(W *w, Doc *d) {
    W *box = gtk_widget_get_parent(w);
    W *dest_w = g_object_get_data(G_OBJECT(box), "split_out");
    W *chunk_w = g_object_get_data(G_OBJECT(box), "split_chunk");
    const char *dest = TXT(dest_w);
    if (!*dest) { msg(d->s, "Enter a new destination folder path"); return; }
    const char *chunk = *TXT(chunk_w) ? TXT(chunk_w) : "1";
    job(d->s, NULL, "split", dest, (char *[]){d->pdf, (char *)chunk, NULL}, NULL);
}
static void pdf_pro_run_pages(W *w, Doc *d) {
    W *box = gtk_widget_get_parent(w);
    W *out_w = g_object_get_data(G_OBJECT(box), "out");
    W *spec_w = g_object_get_data(G_OBJECT(box), "page_spec");
    if (!*TXT(out_w) || !*TXT(spec_w)) { msg(d->s, "Enter an output PDF path and page order"); return; }
    job(d->s, NULL, "pages", TXT(out_w), (char *[]){d->pdf, (char *)TXT(spec_w), NULL}, NULL);
}
static void pdf_pro_run_rotate(W *w, Doc *d) {
    W *box = gtk_widget_get_parent(w);
    W *out_w = g_object_get_data(G_OBJECT(box), "out");
    W *rot_w = g_object_get_data(G_OBJECT(box), "rot_page");
    if (!*TXT(out_w)) { msg(d->s, "Enter a new output PDF path"); return; }
    const char *pg = rot_w && *TXT(rot_w) ? TXT(rot_w) : "1";
    job(d->s, NULL, "rotate", TXT(out_w), (char *[]){d->pdf, (char *)pg, NULL}, NULL);
}
static void pdf_pro_run_insert(W *w, Doc *d) {
    W *box = gtk_widget_get_parent(w);
    W *out_w = g_object_get_data(G_OBJECT(box), "out");
    W *ins_w = g_object_get_data(G_OBJECT(box), "insert_pdf");
    W *at_w = g_object_get_data(G_OBJECT(box), "insert_at");
    if (!*TXT(out_w) || !*TXT(ins_w)) { msg(d->s, "Enter an output PDF path and PDF to insert"); return; }
    const char *at = at_w ? TXT(at_w) : "";
    if (*at)
        job(d->s, NULL, "pdf-insert", TXT(out_w), (char *[]){d->pdf, (char *)TXT(ins_w), (char *)at, NULL}, NULL);
    else
        job(d->s, NULL, "pdf-insert", TXT(out_w), (char *[]){d->pdf, (char *)TXT(ins_w), "end", NULL}, NULL);
}
static void pdf_pro_run_create(W *w, Doc *d) {
    W *box = gtk_widget_get_parent(w);
    W *out_w = g_object_get_data(G_OBJECT(box), "out");
    W *pages_w = g_object_get_data(G_OBJECT(box), "create_pages");
    W *size_w = g_object_get_data(G_OBJECT(box), "create_size");
    W *text_w = g_object_get_data(G_OBJECT(box), "create_text");
    if (!*TXT(out_w)) { msg(d->s, "Enter a new output PDF path"); return; }
    const char *pg = *TXT(pages_w) ? TXT(pages_w) : "1";
    const char *sz = *TXT(size_w) ? TXT(size_w) : "A4";
    S(spec) = F("%s|%s", pg, sz);
    job(d->s, NULL, "pdf-create", TXT(out_w), (char *[]){spec, (char *)TXT(text_w), NULL}, NULL);
}
static void pdf_pro_pick_insert(W *w, Doc *d) {
    (void)d;
    W *ins = g_object_get_data(G_OBJECT(gtk_widget_get_parent(w)), "insert_pdf");
    GtkFileChooserNative *n = gtk_file_chooser_native_new(
        "Choose PDF to insert/append", GTK_WINDOW(gtk_widget_get_root(w)),
        GTK_FILE_CHOOSER_ACTION_OPEN, "Use PDF", "Cancel");
    ON(n, "response", pdf_pro_pick_done, ins);
    gtk_native_dialog_show(GTK_NATIVE_DIALOG(n));
}
static void pdf_pro_save_form(W *w, Doc *d) {
    W *box = gtk_widget_get_parent(w);
    W *out_w = g_object_get_data(G_OBJECT(box), "out");
    const char *rev = g_object_get_data(G_OBJECT(box), "revision");
    GPtrArray *controls = g_object_get_data(G_OBJECT(box), "controls");
    if (!*TXT(out_w) || !rev || !controls) { msg(d->s, "Enter a new output PDF path"); return; }
    J *patch = json_object_new_object();
    json_object_object_add(patch, "revision", json_object_new_string(rev));
    J *vals = json_object_new_array();
    for (guint i = 0; i < controls->len; i++) {
        W *cw = g_ptr_array_index(controls, i);
        const char *ref = g_object_get_data(G_OBJECT(cw), "ref");
        const char *kind = g_object_get_data(G_OBJECT(cw), "kind");
        const char *on_state = g_object_get_data(G_OBJECT(cw), "onState");
        if (!ref || !kind) continue;
        S(v) = NULL;
        if (EQ(kind, "checkbox"))
            v = g_strdup(gtk_check_button_get_active(GTK_CHECK_BUTTON(cw)) ? "1" : "0");
        else if (EQ(kind, "choice") && GTK_IS_DROP_DOWN(cw)) {
            GObject *item = gtk_drop_down_get_selected_item(GTK_DROP_DOWN(cw));
            v = item ? g_strdup(gtk_string_object_get_string(GTK_STRING_OBJECT(item))) : g_strdup("");
        } else
            v = g_strdup(TXT(cw));
        J *row = json_object_new_object();
        json_object_object_add(row, "ref", json_object_new_string(ref));
        json_object_object_add(row, "kind", json_object_new_string(kind));
        json_object_object_add(row, "value", json_object_new_string(v));
        if (on_state) json_object_object_add(row, "onState", json_object_new_string(on_state));
        json_object_array_add(vals, row);
    }
    json_object_object_add(patch, "values", vals);
    S(tmp) = scratch("json");
    gboolean saved = pdf_pro_write_private(tmp, json_object_to_json_string(patch));
    json_object_put(patch);
    if (!saved) { msg(d->s, "Could not stage form values"); return; }
    job(d->s, NULL, "pdf-fill", TXT(out_w), (char *[]){d->pdf, tmp, NULL}, NULL);
    dismiss(w);
}
static void pdf_pro_forms_ready(Doc *d, const char *path) {
    J *data = json_object_from_file(path);
    g_unlink(path);
    if (!data) return;
    J *fields = json_object_object_get(data, "fields");
    const char *rev = json_object_get_string(json_object_object_get(data, "revision"));
    W *host = dialog(d->s, "Fill PDF form fields (AcroForm)", 560, 520);
    W *b = pad(box(1, 8), 16);
    APP(host, grow(scroll(b)));
    W *out = entry("New output PDF path (never overwrites original)");
    if (d->export && *TXT(d->export)) gtk_editable_set_text(GTK_EDITABLE(out), TXT(d->export));
    APP(b, out);
    GPtrArray *controls = g_ptr_array_new();
    g_object_set_data_full(G_OBJECT(b), "controls", controls, (GDestroyNotify)g_ptr_array_unref);
    g_object_set_data_full(G_OBJECT(b), "revision", g_strdup(rev ? rev : ""), g_free);
    g_object_set_data(G_OBJECT(b), "out", out);
    size_t n = fields ? json_object_array_length(fields) : 0;
    if (!n) {
        APP(b, cl(label("No editable AcroForm fields found in this PDF."), "muted"));
    } else {
        for (size_t i = 0; i < n; i++) {
            J *f = json_object_array_get_idx(fields, i);
            const char *name = json_object_get_string(json_object_object_get(f, "name"));
            const char *kind = json_object_get_string(json_object_object_get(f, "kind"));
            const char *value = json_object_get_string(json_object_object_get(f, "value"));
            const char *ref = json_object_get_string(json_object_object_get(f, "ref"));
            const char *on_state = json_object_get_string(json_object_object_get(f, "onState"));
            gboolean ro = json_object_get_boolean(json_object_object_get(f, "readonly"));
            W *cw = NULL;
            if (EQ(kind, "checkbox")) {
                cw = gtk_check_button_new_with_label(name ? name : "Checkbox");
                gtk_check_button_set_active(GTK_CHECK_BUTTON(cw), value && on_state && EQ(value, on_state));
                gtk_widget_set_sensitive(cw, !ro);
                APP(b, cw);
            } else if (EQ(kind, "choice")) {
                APP(b, cl(label(name ? name : "Choice"), "muted"));
                J *opts = json_object_object_get(f, "options");
                size_t no = opts ? json_object_array_length(opts) : 0;
                if (no > 0) {
                    GtkStringList *sl = gtk_string_list_new(NULL);
                    guint sel = 0;
                    for (size_t j = 0; j < no; j++) {
                        const char *s = json_object_get_string(json_object_array_get_idx(opts, j));
                        gtk_string_list_append(sl, s ? s : "");
                        if (value && s && EQ(value, s)) sel = j;
                    }
                    cw = gtk_drop_down_new(G_LIST_MODEL(sl), NULL);
                    gtk_drop_down_set_selected(GTK_DROP_DOWN(cw), sel);
                } else {
                    cw = entry(name ? name : "Choice");
                    if (value) gtk_editable_set_text(GTK_EDITABLE(cw), value);
                }
                gtk_widget_set_sensitive(cw, !ro);
                APP(b, cw);
            } else {
                APP(b, cl(label(name ? name : "Text"), "muted"));
                cw = entry(name ? name : "Text field");
                if (value) gtk_editable_set_text(GTK_EDITABLE(cw), value);
                gtk_widget_set_sensitive(cw, !ro);
                APP(b, cw);
            }
            if (cw && !ro) {
                g_object_set_data_full(G_OBJECT(cw), "ref", g_strdup(ref ? ref : ""), g_free);
                g_object_set_data_full(G_OBJECT(cw), "kind", g_strdup(kind ? kind : "text"), g_free);
                if (on_state) g_object_set_data_full(G_OBJECT(cw), "onState", g_strdup(on_state), g_free);
                g_ptr_array_add(controls, cw);
            }
        }
        cl(btn(b, NULL, "Save filled PDF copy", pdf_pro_save_form, d), "suggested-action");
    }
    json_object_put(data);
}
static void pdf_pro_open_forms(W *w, Doc *d) {
    (void)w;
    if (!d->pdf) return;
    S(path) = scratch("json");
    job(d->s, d, "pdf-forms", path, (char *[]){d->pdf, NULL}, pdf_pro_forms_ready);
}
static void pdf_pro_meta_ready(Doc *d, const char *path) {
    J *info = json_object_from_file(path);
    g_unlink(path);
    if (!info) return;
    W *host = dialog(d->s, "PDF metadata & document summary", 460, 280);
    const char *keys[] = {"Title", "Author", "Subject", "Keywords", "Creator", "Producer", NULL};
    S(summary) = F("Pages: %d  ·  Encrypted: %s",
        json_object_get_int(json_object_object_get(info, "pages")),
        json_object_get_boolean(json_object_object_get(info, "encrypted")) ? "yes" : "no");
    APP(host, cl(label(summary), "section"));
    for (int i = 0; keys[i]; i++) {
        const char *val = json_object_get_string(json_object_object_get(info, keys[i]));
        S(line) = F("%s: %s", keys[i], (val && *val) ? val : "—");
        W *lbl = label(line);
        gtk_label_set_selectable(GTK_LABEL(lbl), TRUE);
        gtk_label_set_wrap(GTK_LABEL(lbl), TRUE);
        APP(host, lbl);
    }
    json_object_put(info);
}
static void pdf_pro_inspect_meta(W *w, Doc *d) {
    (void)w;
    if (!d->pdf) return;
    S(out) = scratch("json");
    job(d->s, d, "pdf-info", out, (char *[]){d->pdf, NULL}, pdf_pro_meta_ready);
}
static void pdf_pro_run_compress(W *w, Doc *d) {
    W *box = gtk_widget_get_parent(w);
    W *out_w = g_object_get_data(G_OBJECT(box), "out");
    if (!*TXT(out_w)) { msg(d->s, "Enter an output PDF path"); return; }
    job(d->s, NULL, "compress", TXT(out_w), (char *[]){d->pdf, NULL}, NULL);
}
static void pdf_pro_run_resize(W *w, Doc *d) {
    W *box = gtk_widget_get_parent(w);
    W *out_w = g_object_get_data(G_OBJECT(box), "out");
    W *spec_w = g_object_get_data(G_OBJECT(box), "resize_spec");
    if (!*TXT(out_w) || !*TXT(spec_w)) { msg(d->s, "Enter output PDF path and target size (e.g. A4, Letter, 600x800)"); return; }
    const char *op = g_object_get_data(G_OBJECT(w),"canvas-only") ? "pdf-canvas" : "pdf-resize";
    job(d->s, NULL, op, TXT(out_w), (char *[]){d->pdf, (char *)TXT(spec_w), NULL}, NULL);
}
static void pdf_searchable_copy(W *w, Doc *d) {
    W *out = g_object_get_data(G_OBJECT(gtk_widget_get_parent(w)), "out");
    if (!*TXT(out)) { msg(d->s, "Choose a new PDF output path"); return; }
    W *lang = g_object_get_data(G_OBJECT(gtk_widget_get_parent(w)), "ocr_lang");
    job(d->s, NULL, "searchable-pdf", TXT(out), (char *[]){d->pdf, (char *)TXT(lang), NULL}, NULL);
}
static void pdf_pro_run_ocr(W *w, Doc *d) {
    W *box = gtk_widget_get_parent(w);
    W *ocr_w = g_object_get_data(G_OBJECT(box), "ocr_out");
    if (!*TXT(ocr_w)) { msg(d->s, "Enter a new .txt path for OCR output"); return; }
    W *lang = g_object_get_data(G_OBJECT(box), "ocr_lang");
    job(d->s, NULL, "ocr", TXT(ocr_w), (char *[]){d->pdf, (char *)TXT(lang), NULL}, NULL);
}
static void pdf_pro_save_bookmarks(W *w, Doc *d) {
    W *box = gtk_widget_get_parent(w);
    W *out_w = g_object_get_data(G_OBJECT(box), "out");
    W *tv = g_object_get_data(G_OBJECT(box), "bm_view");
    if (!*TXT(out_w) || !tv) { msg(d->s, "Enter a new output PDF path"); return; }
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(tv));
    GtkTextIter a, z;
    gtk_text_buffer_get_bounds(buf, &a, &z);
    S(text) = gtk_text_buffer_get_text(buf, &a, &z, FALSE);
    g_auto(GStrv) lines = g_strsplit(text, "\n", -1);
    J *root = json_object_new_object(), *arr = json_object_new_array();
    for (int i = 0; lines[i]; i++) {
        S(line) = g_strdup(lines[i]);
        g_strstrip(line);
        if (!*line) continue;
        int depth = 0;
        const char *start = line;
        while (*start == '>') { depth++; start++; }
        char *end = NULL;
        gint64 pg = g_ascii_strtoll(start, &end, 10);
        const char *title = *end == ':' ? g_strstrip(end + 1) : "";
        if (pg < 1 || pg > G_MAXINT || !*title || depth > 16) {
            json_object_put(root);
            json_object_put(arr);
            msg(d->s, "Use page: Title on each line, with > for each nested level");
            return;
        }
        J *item = json_object_new_object();
        json_object_object_add(item, "depth", json_object_new_int(depth));
        json_object_object_add(item, "page", json_object_new_int((int)pg));
        json_object_object_add(item, "title", json_object_new_string(title));
        json_object_array_add(arr, item);
    }
    json_object_object_add(root, "bookmarks", arr);
    S(tmp) = scratch("json");
    gboolean ok = pdf_pro_write_private(tmp, json_object_to_json_string(root));
    json_object_put(root);
    if (!ok) { msg(d->s, "Could not stage bookmarks"); return; }
    job(d->s, NULL, "pdf-bookmarks-set", TXT(out_w), (char *[]){d->pdf, tmp, NULL}, NULL);
    dismiss(w);
}
static void pdf_pro_bookmarks_ready(Doc *d, const char *path) {
    J *data = json_object_from_file(path);
    g_unlink(path);
    if (!data) return;
    W *host = dialog(d->s, "PDF Bookmarks / Outline", 480, 440);
    W *b = pad(box(1, 8), 16);
    APP(host, grow(b));
    W *out = entry("New output PDF path (never overwrites original)");
    if (d->export && *TXT(d->export)) gtk_editable_set_text(GTK_EDITABLE(out), TXT(d->export));
    APP(b, out);
    APP(b, cl(label("1: Chapter     >2: Section     >>3: Topic  ·  One per line"), "muted"));
    APP(b, cl(label("Saved bookmarks open expanded at fit page."), "muted"));
    W *tv = gtk_text_view_new();
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(tv), GTK_WRAP_WORD_CHAR);
    GString *gs = g_string_new(NULL);
    J *bms = json_object_object_get(data, "bookmarks");
    for (size_t i = 0; bms && i < json_object_array_length(bms); i++) {
        J *bm = json_object_array_get_idx(bms, i);
        int depth = json_object_get_int(json_object_object_get(bm, "depth"));
        for (int j = 0; j < depth; j++) g_string_append_c(gs, '>');
        g_string_append_printf(gs, "%d: %s\n",
            MAX(1, json_object_get_int(json_object_object_get(bm, "page"))),
            json_object_get_string(json_object_object_get(bm, "title")) ?: "");
    }
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(tv)), gs->str, -1);
    g_string_free(gs, TRUE);
    json_object_put(data);
    APP(b, grow(scroll(tv)));
    g_object_set_data(G_OBJECT(b), "out", out);
    g_object_set_data(G_OBJECT(b), "bm_view", tv);
    cl(btn(b, NULL, "Save bookmarks to PDF copy", pdf_pro_save_bookmarks, d), "suggested-action");
}
static void pdf_pro_open_bookmarks(W *w, Doc *d) {
    (void)w;
    if (!d->pdf) return;
    S(path) = scratch("json");
    job(d->s, d, "pdf-bookmarks-get", path, (char *[]){d->pdf, NULL}, pdf_pro_bookmarks_ready);
}
static void pdf_pro_open(W *w, Doc *d) {
    (void)w;
    if (!d->pdf) return;
    W *host = dialog(d->s, "PDF Studio Pro", 520, 620);
    W *b = pad(box(1, 8), 18);
    APP(host, scroll(b));
    W *out = entry("New output PDF path");
    if (d->export && *TXT(d->export)) gtk_editable_set_text(GTK_EDITABLE(out), TXT(d->export));
    APP(b, cl(label("Output PDF (never overwrites original)"), "section"));
    APP(b, out);
    g_object_set_data(G_OBJECT(b), "out", out);

    APP(b, cl(label("Watermark"), "section"));
    W *wm_text = entry("CONFIDENTIAL");
    W *wm_op = entry("Opacity % (5–100, default 18)");
    APP(b, wm_text); APP(b, wm_op);
    g_object_set_data(G_OBJECT(b), "wm_text", wm_text);
    g_object_set_data(G_OBJECT(b), "wm_opacity", wm_op);
    btn(b, NULL, "Apply watermark", pdf_pro_run_wm, d);

    APP(b, cl(label("Background colour"), "section"));
    W *bg_color = entry("Colour #RRGGBB");
    W *bg_opacity = entry("Opacity % (100)");
    gtk_editable_set_text(GTK_EDITABLE(bg_color), "#FFFFFF");
    gtk_editable_set_text(GTK_EDITABLE(bg_opacity), "100");
    APP(b, bg_color); APP(b, bg_opacity);
    g_object_set_data(G_OBJECT(b), "bg_color", bg_color);
    g_object_set_data(G_OBJECT(b), "bg_opacity", bg_opacity);
    btn(b, NULL, "Apply page background", pdf_pro_run_bg, d);

    APP(b, cl(label("Page numbers"), "section"));
    W *pn_pos = entry("bottom-center | bottom-right | bottom-left | top-center | top-right");
    W *pn_prefix = entry("Optional prefix (e.g. Page )");
    APP(b, pn_pos); APP(b, pn_prefix);
    g_object_set_data(G_OBJECT(b), "pn_pos", pn_pos);
    g_object_set_data(G_OBJECT(b), "pn_prefix", pn_prefix);
    btn(b, NULL, "Add page numbers", pdf_pro_run_pn, d);

    APP(b, cl(label("Link region • page and percentages from top left"), "section"));
    W *region = entry("page:left,top,width,height  e.g. 1:10,20,40,5");
    W *target = entry("https://…, mailto:…, #2, #2:fitw, #2:x,y,z or @dest");
    APP(b,region);
    APP(b,target);
    g_object_set_data(G_OBJECT(b),"region",region);
    g_object_set_data(G_OBJECT(b),"target",target);
    btn(b,NULL,"Add link to PDF copy",pdf_pro_link,d);

    APP(b, cl(label("Text & visual signature overlays • page, percentages from top left"), "section"));
    W *ov_page = entry("Page (1)"); gtk_editable_set_text(GTK_EDITABLE(ov_page), "1");
    W *ov_x = entry("X % (8)"); gtk_editable_set_text(GTK_EDITABLE(ov_x), "8");
    W *ov_y = entry("Y % from top (90)"); gtk_editable_set_text(GTK_EDITABLE(ov_y), "90");
    W *ov_size = entry("Font size pt (18)"); gtk_editable_set_text(GTK_EDITABLE(ov_size), "18");
    W *ov_color = entry("Colour #RRGGBB"); gtk_editable_set_text(GTK_EDITABLE(ov_color), "#1B2A41");
    W *ov_opacity = entry("Opacity % (100)"); gtk_editable_set_text(GTK_EDITABLE(ov_opacity), "100");
    W *ov_italic = entry("Italic (0/1)"); gtk_editable_set_text(GTK_EDITABLE(ov_italic), "0");
    W *ov_text = entry("Text or typed signature");
    APP(b, ov_page);
    W *ov_row1 = box(0, 6); APP(b, ov_row1); APP(ov_row1, ov_x); APP(ov_row1, ov_y);
    W *ov_row2 = box(0, 6); APP(b, ov_row2); APP(ov_row2, ov_size); APP(ov_row2, ov_color); APP(ov_row2, ov_opacity); APP(ov_row2, ov_italic);
    APP(b, ov_text);
    g_object_set_data(G_OBJECT(b), "ov_page", ov_page);
    g_object_set_data(G_OBJECT(b), "ov_x", ov_x);
    g_object_set_data(G_OBJECT(b), "ov_y", ov_y);
    g_object_set_data(G_OBJECT(b), "ov_size", ov_size);
    g_object_set_data(G_OBJECT(b), "ov_color", ov_color);
    g_object_set_data(G_OBJECT(b), "ov_opacity", ov_opacity);
    g_object_set_data(G_OBJECT(b), "ov_italic", ov_italic);
    g_object_set_data(G_OBJECT(b), "ov_text", ov_text);
    btn(b, NULL, "Add text / typed signature overlay", pdf_pro_run_overlay_text, d);
    W *ov_w = entry("Image width % (32)"); gtk_editable_set_text(GTK_EDITABLE(ov_w), "32");
    W *ov_h = entry("Image height % (12)"); gtk_editable_set_text(GTK_EDITABLE(ov_h), "12");
    W *ov_image = entry("Image or drawn signature PNG/JPEG path");
    W *ov_row3 = box(0, 6); APP(b, ov_row3); APP(ov_row3, ov_w); APP(ov_row3, ov_h);
    APP(b, ov_image);
    g_object_set_data(G_OBJECT(b), "ov_w", ov_w);
    g_object_set_data(G_OBJECT(b), "ov_h", ov_h);
    g_object_set_data(G_OBJECT(b), "ov_image", ov_image);
    W *ov_buttons = box(0, 6); APP(b, ov_buttons);
    g_object_set_data(G_OBJECT(ov_buttons), "ov_image", ov_image);
    // Button callbacks read controls from their parent box.
    g_object_set_data(G_OBJECT(ov_buttons), "out", out);
    g_object_set_data(G_OBJECT(ov_buttons), "ov_page", ov_page);
    g_object_set_data(G_OBJECT(ov_buttons), "ov_x", ov_x);
    g_object_set_data(G_OBJECT(ov_buttons), "ov_y", ov_y);
    g_object_set_data(G_OBJECT(ov_buttons), "ov_w", ov_w);
    g_object_set_data(G_OBJECT(ov_buttons), "ov_h", ov_h);
    g_object_set_data(G_OBJECT(ov_buttons), "ov_opacity", ov_opacity);
    btn(ov_buttons, NULL, "Choose image…", pdf_pro_pick_image, d);
    btn(ov_buttons, NULL, "Add image / drawn signature overlay", pdf_pro_run_overlay_image, d);

    APP(b, cl(label("Forms (AcroForm)"), "section"));
    btn(b, NULL, "Inspect & fill PDF form fields…", pdf_pro_open_forms, d);

    APP(b, cl(label("Compress, resize & offline OCR"), "section"));
    btn(b, NULL, "Compress / optimize PDF", pdf_pro_run_compress, d);
    W *resize_spec = entry("Page size: A4, Letter, A3, Legal, or WxH pt");
    gtk_editable_set_text(GTK_EDITABLE(resize_spec), "A4");
    APP(b, resize_spec);
    g_object_set_data(G_OBJECT(b), "resize_spec", resize_spec);
    btn(b, NULL, "Fit visible content to new page size", pdf_pro_run_resize, d);
    W *canvas = btn(b, NULL, "Change bounds only · may clip or reveal content", pdf_pro_run_resize, d);
    g_object_set_data(G_OBJECT(canvas), "canvas-only", b);
    APP(b, label("Installed OCR languages · e.g. eng or eng+hin"));
    W *lang = entry("Tesseract language codes");
    gtk_editable_set_text(GTK_EDITABLE(lang), "eng");
    g_object_set_data(G_OBJECT(b), "ocr_lang", lang);
    APP(b, lang);
    W *warning = gtk_label_new("Check recognized text for errors. Searchable copies flatten visible pages to images with OCR text. Forms, links, signatures and local ink are omitted. Keep the original.");
    gtk_label_set_wrap(GTK_LABEL(warning), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(warning), 48);
    APP(b, warning);
    btn(b, NULL, "Create searchable PDF copy", pdf_searchable_copy, d);
    W *ocr_out = entry("New .txt path for offline OCR output");
    if (d->pdf) { S(ocr_def) = F("%s.ocr.txt", d->pdf); gtk_editable_set_text(GTK_EDITABLE(ocr_out), ocr_def); }
    APP(b, ocr_out);
    g_object_set_data(G_OBJECT(b), "ocr_out", ocr_out);
    btn(b, NULL, "Run offline OCR to text file", pdf_pro_run_ocr, d);

    APP(b, cl(label("Bookmarks / Outline"), "section"));
    btn(b, NULL, "Edit PDF bookmarks / outline…", pdf_pro_open_bookmarks, d);

    APP(b, cl(label("Extract, reorder, duplicate & insert pages"), "section"));
    W *page_spec = entry("Pages e.g. 1,3,2,2,4-z");
    APP(b, page_spec);
    g_object_set_data(G_OBJECT(b), "page_spec", page_spec);
    btn(b, NULL, "Export selected / reordered pages", pdf_pro_run_pages, d);
    W *rot_page = entry("Rotate page +90° (1-based)");
    gtk_editable_set_text(GTK_EDITABLE(rot_page), "1");
    W *rot_row = box(0, 6); APP(b, rot_row); APP(rot_row, rot_page);
    g_object_set_data(G_OBJECT(rot_row), "out", out);
    g_object_set_data(G_OBJECT(rot_row), "rot_page", rot_page);
    btn(rot_row, NULL, "Rotate page +90°", pdf_pro_run_rotate, d);
    W *insert_pdf = entry("PDF path to insert / append");
    W *insert_at = entry("Insert before page (blank = append)");
    APP(b, insert_pdf);
    APP(b, insert_at);
    W *ins_row = box(0, 6); APP(b, ins_row);
    g_object_set_data(G_OBJECT(ins_row), "out", out);
    g_object_set_data(G_OBJECT(ins_row), "insert_pdf", insert_pdf);
    g_object_set_data(G_OBJECT(ins_row), "insert_at", insert_at);
    btn(ins_row, NULL, "Choose PDF…", pdf_pro_pick_insert, d);
    btn(ins_row, NULL, "Insert / append to output PDF", pdf_pro_run_insert, d);

    APP(b, cl(label("Create new PDF"), "section"));
    W *cr_pages = entry("Pages (1)"); gtk_editable_set_text(GTK_EDITABLE(cr_pages), "1");
    W *cr_size = entry("Size (A4, Letter, A3, Legal, WxH)"); gtk_editable_set_text(GTK_EDITABLE(cr_size), "A4");
    W *cr_row = box(0, 6); APP(b, cr_row); APP(cr_row, cr_pages); APP(cr_row, cr_size);
    W *cr_text = entry("Optional initial text (page 1)");
    APP(b, cr_text);
    g_object_set_data(G_OBJECT(b), "create_pages", cr_pages);
    g_object_set_data(G_OBJECT(b), "create_size", cr_size);
    g_object_set_data(G_OBJECT(b), "create_text", cr_text);
    btn(b, NULL, "Create new PDF at output path", pdf_pro_run_create, d);

    APP(b, cl(label("Split into page PDFs"), "section"));
    W *split_out = entry("New destination folder path (must not exist)");
    W *split_chunk = entry("Pages per file (1)");
    gtk_editable_set_text(GTK_EDITABLE(split_chunk), "1");
    W *split_row = box(0, 6); APP(b, split_row); APP(split_row, split_chunk);
    APP(split_row, split_out);
    g_object_set_data(G_OBJECT(b), "split_out", split_out);
    g_object_set_data(G_OBJECT(b), "split_chunk", split_chunk);
    btn(b, NULL, "Split PDF into folder", pdf_pro_run_split, d);

    APP(b, cl(label("Metadata (/Info)"), "section"));
    W *m_title = entry("Title");
    W *m_author = entry("Author");
    W *m_subject = entry("Subject");
    APP(b, m_title); APP(b, m_author); APP(b, m_subject);
    g_object_set_data(G_OBJECT(b), "m_title", m_title);
    g_object_set_data(G_OBJECT(b), "m_author", m_author);
    g_object_set_data(G_OBJECT(b), "m_subject", m_subject);
    W *mrow = box(0, 6); APP(b, mrow);
    g_object_set_data(G_OBJECT(mrow), "out", out);
    g_object_set_data(G_OBJECT(mrow), "m_title", m_title);
    g_object_set_data(G_OBJECT(mrow), "m_author", m_author);
    g_object_set_data(G_OBJECT(mrow), "m_subject", m_subject);
    btn(mrow, NULL, "Inspect metadata", pdf_pro_inspect_meta, d);
    btn(mrow, NULL, "Update metadata", pdf_pro_run_meta, d);

    APP(b, cl(label("AES-256 Protection"), "section"));
    W *pw = entry("Password (staged privately, cleared after submit)");
    gtk_entry_set_visibility(GTK_ENTRY(pw), FALSE);
    APP(b, pw);
    g_object_set_data(G_OBJECT(b), "pw", pw);
    W *prow = box(0, 6); APP(b, prow);
    // Store pointers on prow too because callbacks read parent.
    g_object_set_data(G_OBJECT(prow), "pw", pw);
    g_object_set_data(G_OBJECT(prow), "out", out);
    btn(prow, NULL, "Encrypt PDF (AES-256)", pdf_pro_encrypt, d);
    btn(prow, NULL, "Unlock PDF", pdf_pro_decrypt, d);
    APP(b, cl(label("Certificates · Poppler"), "section"));
    W *cert = entry("Certificate nickname from the configured store");
    APP(b, cert);
    g_object_set_data(G_OBJECT(b), "certificate", cert);
    W *queries = box(0, 6); APP(b, queries);
    W *list = btn(queries, NULL, "List certificates", certificate_query, d);
    W *verify = btn(queries, NULL, "Verify signatures", certificate_query, d);
    g_object_set_data(G_OBJECT(list), "op", "pdf-certificates");
    g_object_set_data(G_OBJECT(verify), "op", "pdf-verify");
    btn(b, NULL, "Sign new copy with certificate (CAdES)", certificate_sign, d);
    btn(b, NULL, "Remove pixels on current page…", redaction_start, d);
}
