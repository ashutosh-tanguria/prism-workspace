#include <archive.h>
#include <archive_entry.h>
#include <cairo-pdf.h>
#include <gio/gio.h>
#include <glib/gstdio.h>
static int unpack(char **v) {
    gboolean extract = !strcmp(v[0], "extract");
    FILE *f = extract ? NULL : fopen(v[1], "w");
    if (!extract && !f)
        return 1;
    struct archive *r = archive_read_new();
    struct archive_entry *e;
    archive_read_support_filter_all(r);
    archive_read_support_format_all(r);
    if (archive_read_open_filename(r, v[2], 65536))
        return 1;
    if (extract && g_mkdir(v[1], 0700))
        return 1;
    int code, count = 0;
    gint64 total = 0;
    while ((code = archive_read_next_header(r, &e)) == ARCHIVE_OK) {
        const char *n = archive_entry_pathname(e);
        if (!n || ++count > 10000 || strlen(n) > 2048)
            return 1;
        if (!extract) {
            fprintf(f, "%10ld   %s\n", (long)archive_entry_size(e), n);
            continue;
        }
        if (*n == '/' || strstr(n, "..") || archive_entry_hardlink(e) || archive_entry_symlink(e))
            return 1;
        g_autofree char *p = g_build_filename(v[1], n, NULL);
        if (archive_entry_filetype(e) == AE_IFDIR) {
            if (g_mkdir_with_parents(p, 0700))
                return 1;
            continue;
        }
        if (archive_entry_filetype(e) != AE_IFREG)
            return 1;
        g_autofree char *d = g_path_get_dirname(p);
        if (g_mkdir_with_parents(d, 0700))
            return 1;
        FILE *out = fopen(p, "wx");
        if (!out)
            return 1;
        char buf[65536];
        ssize_t len;
        while ((len = archive_read_data(r, buf, sizeof buf)) > 0) {
            if ((total += len) > 512 * 1024 * 1024 || fwrite(buf, 1, len, out) != (size_t)len)
                return 1;
        }
        if (fclose(out) || len < 0)
            return 1;
    }
    archive_read_free(r);
    return code != ARCHIVE_EOF || (f && fclose(f));
}
static int index_dir(const char *, gboolean);
#include "pdf_worker.h"
#include "redaction.h"
#include "pdf_words.h"
static int annotated_pdf(const char *, const char *, const char *);
// Pango supplies script shaping, font fallback and wrapping for page-one text.
static int seeded_pdf(char **v) {
    int pages = atoi(v[2]);
    double w = g_ascii_strtod(v[3], NULL), h = g_ascii_strtod(v[4], NULL);
    double margin = MIN(42., MIN(w,h)/6.);
    cairo_surface_t *surface = cairo_pdf_surface_create(v[1], w, h);
    cairo_t *c = cairo_create(surface);
    PangoLayout *layout = pango_cairo_create_layout(c);
    PangoFontDescription *font = pango_font_description_from_string("Sans 12");
    pango_cairo_context_set_resolution(pango_layout_get_context(layout),72);
    pango_layout_set_font_description(layout,font);
    pango_font_description_free(font);
    pango_layout_set_width(layout,(w-2*margin)*PANGO_SCALE);
    pango_layout_set_wrap(layout,PANGO_WRAP_WORD_CHAR);
    pango_layout_set_text(layout,v[5],-1);
    PangoRectangle ink, logical;
    pango_layout_get_extents(layout,&ink,&logical);
    gboolean ok = !pango_layout_get_unknown_glyphs_count(layout) &&
        logical.height <= (h-2*margin)*PANGO_SCALE &&
        logical.width <= (w-2*margin)*PANGO_SCALE &&
        ink.x + ink.width <= (w-margin)*PANGO_SCALE &&
        ink.y + ink.height <= (h-margin)*PANGO_SCALE;
    if (ok) {
        cairo_move_to(c,margin,margin);
        pango_cairo_show_layout(c,layout);
        for (int i=0; i<pages; i++) cairo_show_page(c);
    }
    g_object_unref(layout);
    ok = ok && cairo_status(c)==CAIRO_STATUS_SUCCESS;
    cairo_destroy(c);
    cairo_surface_finish(surface);
    ok = ok && cairo_surface_status(surface)==CAIRO_STATUS_SUCCESS;
    cairo_surface_destroy(surface);
    return !ok;
}
int codec(int argc, char **v) {
    if (argc == 6 && !strcmp(v[0],"seeded-pdf")) return seeded_pdf(v);
    if (argc == 5 && !strcmp(v[0], "redact-pixels")) return redact_pixels(v[1], v[2], v[3], v[4]);
    if (argc == 4 && !strcmp(v[0], "annotated-pdf")) return annotated_pdf(v[1],v[2],v[3]);
    if (argc == 5 && !strcmp(v[0], "pdf-words")) return pdf_words_native(v[2], v[1], atoi(v[3]), atoi(v[4]));
    if ((argc == 3 || argc == 5) && !strcmp(v[0], "pdf-native")) return pdf_convert_native(argc,v);
    if (argc == 2 && !strcmp(v[0], "--pdf-worker")) return pdf_worker(v[1]);
    if ((argc == 3 || argc == 4) && !strcmp(v[0], "index"))
        return index_dir(v[2],argc==4 && !strcmp(v[3],"tree"));
    if (!strcmp(v[0], "list") || !strcmp(v[0], "extract"))
        return unpack(v);
    cairo_surface_t *s = NULL;
    for (int i = 2; i < argc; i++) {
        int size = !strcmp(v[0], "thumbnail") ? 320 : 0;
        if (!strcmp(v[0], "png") && argc == 4)
            size = CLAMP(atoi(v[3]), 1, 8192);
        g_autoptr(GdkPixbuf) b = size ? gdk_pixbuf_new_from_file_at_scale(v[i], size, size, TRUE, NULL)
                                      : gdk_pixbuf_new_from_file(v[i], NULL);
        if (!b)
            return 1;
        if (strcmp(v[0], "images-pdf")) {
            gboolean jpg = !strcmp(v[0], "jpeg");
            if (!strcmp(v[0], "rotate-image"))
                b = gdk_pixbuf_rotate_simple(b, GDK_PIXBUF_ROTATE_CLOCKWISE);
            if (!strcmp(v[0], "flip"))
                b = gdk_pixbuf_flip(b, TRUE);
            return !gdk_pixbuf_save(b, v[1], jpg ? "jpeg" : "png", NULL, NULL);
        }
        int w = gdk_pixbuf_get_width(b), h = gdk_pixbuf_get_height(b);
        if (!s)
            s = cairo_pdf_surface_create(v[1], w, h);
        cairo_pdf_surface_set_size(s, w, h);
        cairo_t *c = cairo_create(s);
        gdk_cairo_set_source_pixbuf(c, b, 0, 0);
        cairo_paint(c);
        cairo_show_page(c);
        cairo_destroy(c);
    }
    cairo_surface_finish(s);
    int err = cairo_surface_status(s);
    cairo_surface_destroy(s);
    return err;
}
