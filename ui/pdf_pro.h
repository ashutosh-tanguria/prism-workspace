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

    APP(b, cl(label("Page numbers"), "section"));
    W *pn_pos = entry("bottom-center | bottom-right | bottom-left | top-center | top-right");
    W *pn_prefix = entry("Optional prefix (e.g. Page )");
    APP(b, pn_pos); APP(b, pn_prefix);
    g_object_set_data(G_OBJECT(b), "pn_pos", pn_pos);
    g_object_set_data(G_OBJECT(b), "pn_prefix", pn_prefix);
    btn(b, NULL, "Add page numbers", pdf_pro_run_pn, d);

    APP(b, cl(label("Metadata (/Info)"), "section"));
    W *m_title = entry("Title");
    W *m_author = entry("Author");
    W *m_subject = entry("Subject");
    APP(b, m_title); APP(b, m_author); APP(b, m_subject);
    g_object_set_data(G_OBJECT(b), "m_title", m_title);
    g_object_set_data(G_OBJECT(b), "m_author", m_author);
    g_object_set_data(G_OBJECT(b), "m_subject", m_subject);
    btn(b, NULL, "Update metadata", pdf_pro_run_meta, d);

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
}
