// UTF-8 text and one rectangle per Unicode character, in Poppler page space.
typedef struct { double x1, y1, x2, y2; } PrismGlyph;
extern char *poppler_page_get_text(GObject *);
extern gboolean poppler_page_get_text_layout(GObject *, PrismGlyph **, guint *);

static int pdf_words_native(const char *path, const char *output, int first, int last) {
    g_autoptr(GObject) doc = pdf_open_native(path);
    if (!doc) return 1;
    FILE *out = fopen(output, "wb");
    if (!out) return 2;
    int pages = poppler_document_get_n_pages(doc), words = 0;
    gboolean ok = pages > 0;
    for (int i = first - 1; ok && i < MIN(last,pages); i++) {
        if (words >= 100000 || ftell(out) >= 16000000) { ok = FALSE; break; }
        g_autoptr(GObject) page = poppler_document_get_page(doc, i);
        if (!page) { ok = FALSE; break; }
        double w, h;
        poppler_page_get_size(page, &w, &h);
        fprintf(out, "1\t%d\t0\t0\t0\t0\t0\t0\t%.6f\t%.6f\t-1\t###PAGE###\n", i + 1, w, h);
        g_autofree char *text = poppler_page_get_text(page);
        if (!text || !*text) continue;
        g_autofree PrismGlyph *boxes = NULL;
        guint count = 0;
        if (!poppler_page_get_text_layout(page, &boxes, &count) ||
            !g_utf8_validate(text, -1, NULL) || g_utf8_strlen(text, -1) != count) {
            ok = FALSE;
            break;
        }
        const char *start = NULL, *p = text;
        PrismGlyph r = {0};
        for (guint j = 0; j <= count && words < 100000; j++, p = g_utf8_next_char(p)) {
            if (j == count || g_unichar_isspace(g_utf8_get_char(p)) || g_unichar_iscntrl(g_utf8_get_char(p))) {
                if (start && p - start > 16384) { ok = FALSE; break; }
                if (start) {
                    fprintf(out, "5\t%d\t0\t0\t0\t0\t%.5f\t%.5f\t%.5f\t%.5f\t0\t%.*s\n",
                            i + 1, r.x1, r.y1, r.x2-r.x1, r.y2-r.y1, (int)(p-start), start);
                    words++; if (words >= 100000 || ftell(out) >= 16000000) { ok = FALSE; break; }
                }
                start = NULL;
                if (j == count) break;
            } else if (!start) {
                start = p;
                r = boxes[j];
            } else {
                r.x1 = MIN(r.x1, boxes[j].x1); r.y1 = MIN(r.y1, boxes[j].y1);
                r.x2 = MAX(r.x2, boxes[j].x2); r.y2 = MAX(r.y2, boxes[j].y2);
            }
        }
    }
    if (ferror(out)) ok = FALSE;
    return fclose(out) || !ok;
}
