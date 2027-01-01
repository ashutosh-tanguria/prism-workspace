#include <cairo-svg.h>
#include "model.h"
#include "pictures.h"
#include "inline.h"
typedef struct {
    Doc *d;
    J *root, *pages, *p;
    W *source_url, *header, *footer, *margin, *slide_layout, *slide_transition, *slide_entrance;
    W *object_effect, *object_delay, *object_duration;
    int kind, index, selected, part, parts;
    W *chart;
    W *area, *editor, *body, *notes, *page, *paper, *face, *layout, *cells, *input, *formula, *sheet_name, *tools,
        *grid, *preview, *layers, *slide_list;
    gboolean loading, present, resizing, follow_cursor, selecting_text;
    int dragging_guide;
    double scale, x0, y0, ox, oy, guide_x, guide_y;
    guint timer;
    GQueue undo, redo;
    char *saved, *revision;
    int revision_page;
    W *presenter, *presenter_info, *presenter_notes;
    guint presenter_timer;
    gint64 presenter_start;
} Studio;
static void color(cairo_t *c, const char *hex) {
    GdkRGBA rgba;
    gdk_rgba_parse(&rgba, hex);
    gdk_cairo_set_source_rgba(c, &rgba);
}
static void font_style(PangoLayout *l, int face, double size, gboolean heavy, gboolean italic) {
    PangoFontDescription *f = pango_font_description_new();
    pango_font_description_set_family(f, fonts[face]);
    pango_font_description_set_absolute_size(f, size * PANGO_SCALE);
    pango_font_description_set_weight(f, heavy ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
    pango_font_description_set_style(f, italic ? PANGO_STYLE_ITALIC : PANGO_STYLE_NORMAL);
    pango_layout_set_font_description(l, f);
    pango_font_description_free(f);
}
static void font(PangoLayout *l, int face, double size, gboolean heavy) {
    font_style(l, face, size, heavy, FALSE);
}
#include "tables.h"
static void typeset(cairo_t *c, const char *s, int face, double size, double x, double y, double width,
                    gboolean bold) {
    g_autoptr(PangoLayout) l = pango_cairo_create_layout(c);
    font(l, face, size, bold);
    pango_layout_set_width(l, width * PANGO_SCALE);
    pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
    pango_layout_set_text(l, s, -1);
    cairo_move_to(c, x, y);
    pango_cairo_show_layout(c, l);
}
// Four distinct styles bound recursion. Parse only escaped text.
static void rich_span(GString *out, const char *text, const char *limit, unsigned active) {
    const char *codes[] = {"**","//","__","~~"};
    const char *tags[] = {"b","i","u","s"};
    for (const char *p = text; p < limit;) {
        gboolean hit = FALSE;
        for (int j=0; j<4 && limit-p>=4; j++) {
            if ((active & (1u<<j)) || !g_str_has_prefix(p,codes[j])) continue;
            const char *end = g_strstr_len(p+2,limit-p-2,codes[j]);
            if (!end) continue;
            g_string_append_printf(out,"<%s>",tags[j]);
            rich_span(out,p+2,end,active | (1u<<j));
            g_string_append_printf(out,"</%s>",tags[j]);
            p = end+2;
            hit = TRUE;
            break;
        }
        if (!hit) g_string_append_c(out,*p++);
    }
}
static char *rich(const char *s) {
    S(raw) = g_markup_escape_text(s,-1);
    GString *out = g_string_new(NULL);
    rich_span(out,raw,raw+strlen(raw),0);
    return g_string_free(out,FALSE);
}
#include "slides.h"
#include "slide_import.h"
#include "slide_data.h"
static void slide_arrow(cairo_t *c, double x, double y, double angle, double width) {
    double head = MAX(6., 4. * width);
    for (int j = -1; j <= 1; j += 2) {
        cairo_move_to(c, x, y);
        cairo_line_to(c, x - head * cos(angle + j * .52), y - head * sin(angle + j * .52));
    }
}
static void slide_line_draw(cairo_t *c, J *l, double x, double y, double w, double h) {
    double ax = integer(l, "flipH") ? x + w : x;
    double ay = integer(l, "flipV") ? y + h : y;
    double bx = x + w - (ax - x), by = y + h - (ay - y);
    color(c, slide_color(l, "stroke", "#4B5563"));
    double width = MAX(.25, field(l, "strokeWidth") ? val(l, "strokeWidth") : 1);
    cairo_set_line_width(c, width);
    cairo_set_line_cap(c, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(c, CAIRO_LINE_JOIN_ROUND);
    int route = integer(l, "route");
    double end_a = atan2(by - ay, bx - ax), start_a = atan2(ay - by, ax - bx);
    cairo_move_to(c, ax, ay);
    if (route == 1) {
        // Elbow connectors turn once at the opposite corner.
        cairo_line_to(c, bx, ay);
        cairo_line_to(c, bx, by);
        end_a = atan2(by - ay, 0);
        start_a = atan2(0, ax - bx);
    } else if (route == 2) {
        double mx = (ax + bx) / 2;
        cairo_curve_to(c, mx, ay, mx, by, bx, by);
        end_a = atan2(0, bx - mx);
        start_a = atan2(0, ax - mx);
    } else {
        cairo_line_to(c, bx, by);
    }
    if (integer(l, "arrow")) slide_arrow(c, bx, by, end_a, width);
    if (integer(l, "arrowStart")) slide_arrow(c, ax, ay, start_a, width);
    cairo_stroke(c);
}
static gboolean slide_poly_path(cairo_t *c, J *l, double x, double y, double w, double h) {
    const char *s = str(l, "shape");
    if (!s) return FALSE;
    if (EQ(s,"ellipse")) {
        cairo_save(c);
        cairo_translate(c,x+w/2,y+h/2);
        cairo_scale(c,w/2,h/2);
        cairo_arc(c,0,0,1,0,2*G_PI);
        cairo_restore(c);
        return TRUE;
    }
    if (!strcmp(s, "roundRect")) {
        double r = MIN(w, h) * .12;
        cairo_new_sub_path(c);
        cairo_arc(c, x + w - r, y + r, r, -G_PI / 2, 0);
        cairo_arc(c, x + w - r, y + h - r, r, 0, G_PI / 2);
        cairo_arc(c, x + r, y + h - r, r, G_PI / 2, G_PI);
        cairo_arc(c, x + r, y + r, r, G_PI, 3 * G_PI / 2);
        cairo_close_path(c);
        return TRUE;
    }
#define SP(u, v) cairo_line_to(c, x + (u) * w, y + (v) * h)
#define SM(u, v) cairo_move_to(c, x + (u) * w, y + (v) * h)
    if (!strcmp(s, "rect")) { SM(0, 0); SP(1, 0); SP(1, 1); SP(0, 1); }
    else if (!strcmp(s, "triangle")) { SM(.5, 0); SP(1, 1); SP(0, 1); }
    else if (!strcmp(s, "rtTriangle")) { SM(0, 0); SP(0, 1); SP(1, 1); }
    else if (!strcmp(s, "can")) {
        double rx = w / 2, ry = MIN(h * .09, h / 2);
        cairo_new_sub_path(c);
        cairo_move_to(c, x, y + ry);
        cairo_save(c);
        cairo_translate(c, x + rx, y + ry);
        cairo_scale(c, rx, ry);
        cairo_arc(c, 0, 0, 1, G_PI, 2 * G_PI);
        cairo_restore(c);
        cairo_line_to(c, x + w, y + h - ry);
        cairo_save(c);
        cairo_translate(c, x + rx, y + h - ry);
        cairo_scale(c, rx, ry);
        cairo_arc(c, 0, 0, 1, 0, G_PI);
        cairo_restore(c);
    }
    else if (!strcmp(s, "document")) {
        SM(0, 0); SP(1, 0); SP(1, .82);
        cairo_curve_to(c, x + .75 * w, y + h * 1.02, x + .25 * w, y + h * .68, x, y + h * .9);
    }
    else if (!strcmp(s, "diamond")) { SM(.5, 0); SP(1, .5); SP(.5, 1); SP(0, .5); }
    else if (!strcmp(s, "parallelogram")) { SM(.25, 0); SP(1, 0); SP(.75, 1); SP(0, 1); }
    else if (!strcmp(s, "trapezoid")) { SM(.25, 0); SP(.75, 0); SP(1, 1); SP(0, 1); }
    else if (!strcmp(s, "pentagon")) { SM(.5, 0); SP(1, .38); SP(.81, 1); SP(.19, 1); SP(0, .38); }
    else if (!strcmp(s, "hexagon")) { SM(.25, 0); SP(.75, 0); SP(1, .5); SP(.75, 1); SP(.25, 1); SP(0, .5); }
    else if (!strcmp(s, "octagon")) { SM(.29, 0); SP(.71, 0); SP(1, .29); SP(1, .71); SP(.71, 1); SP(.29, 1); SP(0, .71); SP(0, .29); }
    else if (!strcmp(s, "rightArrow")) { SM(0, .3); SP(.65, .3); SP(.65, 0); SP(1, .5); SP(.65, 1); SP(.65, .7); SP(0, .7); }
    else if (!strcmp(s, "leftArrow")) { SM(1, .3); SP(.35, .3); SP(.35, 0); SP(0, .5); SP(.35, 1); SP(.35, .7); SP(1, .7); }
    else if (!strcmp(s, "upArrow")) { SM(.3, 1); SP(.3, .35); SP(0, .35); SP(.5, 0); SP(1, .35); SP(.7, .35); SP(.7, 1); }
    else if (!strcmp(s, "downArrow")) { SM(.3, 0); SP(.3, .65); SP(0, .65); SP(.5, 1); SP(1, .65); SP(.7, .65); SP(.7, 0); }
    else if (!strcmp(s, "chevron")) { SM(0, 0); SP(.75, 0); SP(1, .5); SP(.75, 1); SP(0, 1); SP(.25, .5); }
    else if (!strcmp(s, "homePlate")) { SM(0, 0); SP(.8, 0); SP(1, .5); SP(.8, 1); SP(0, 1); }
    else if (!strcmp(s, "plus")) { SM(.35, 0); SP(.65, 0); SP(.65, .35); SP(1, .35); SP(1, .65); SP(.65, .65); SP(.65, 1); SP(.35, 1); SP(.35, .65); SP(0, .65); SP(0, .35); SP(.35, .35); }
    else if (!strcmp(s, "star5")) {
        for (int i = 0; i < 10; i++) {
            double a = -G_PI / 2 + i * G_PI / 5, r = i % 2 ? .21 : .5;
            double px = x + w * (.5 + r * cos(a)), py = y + h * (.5 + r * sin(a));
            if (!i) cairo_move_to(c, px, py); else cairo_line_to(c, px, py);
        }
    } else {
#undef SP
#undef SM
        return FALSE;
    }
#undef SP
#undef SM
    cairo_close_path(c);
    return TRUE;
}
static int sheet_draw(cairo_t *, J *, J *, int, int, int, int);
enum { SLIDE_BACKGROUND = -2 };
static void paint_layer_range(cairo_t *c, J *p, int paper, int selected, size_t first, size_t end) {
    if (selected == SLIDE_BACKGROUND)
        return;
    J *layers = field(p, "layers");
    for (size_t i = first; i < end; i++) {
        J *l = at(layers, i);
        if (integer(l, "inline"))
            continue;
        double x = val(l, "x"), y = val(l, "y"), w = val(l, "w"), h = val(l, "h");
        // Bitmap quarter turns and percent opacity are applied by place_bitmap.
        gboolean bitmap = integer(l,"type") == 4;
        double rot = val(l, bitmap ? "frameRotation" : "rotation");
        double alpha = !bitmap && field(l, "opacity") ? CLAMP(val(l, "opacity"), 0.05, 1.0) : 1.0;
        gboolean fh = integer(l, "type") != 5 && integer(l, "flipH");
        gboolean fv = integer(l, "type") != 5 && integer(l, "flipV");
        cairo_save(c);
        if (alpha < 0.999) cairo_push_group(c);
        if (rot != 0.0 || fh || fv) {
            cairo_translate(c, x + w / 2.0, y + h / 2.0);
            if (rot != 0.0) cairo_rotate(c, rot * G_PI / 180.0);
            if (fh || fv) cairo_scale(c, fh ? -1.0 : 1.0, fv ? -1.0 : 1.0);
            cairo_translate(c, -(x + w / 2.0), -(y + h / 2.0));
        }
        color(c, slide_color(l, "fill", tones[paper]));
        switch (integer(l, "type")) {
        case 4:
            place_bitmap(c, l, x, y, w, h);
            break;
        case 0:
            cairo_rectangle(c, x, y, w, h);
            cairo_fill(c);
            break;
        case 1:
            cairo_translate(c, x + w / 2, y + h / 2);
            cairo_scale(c, w / 2, h / 2);
            cairo_arc(c, 0, 0, 1, 0, 2 * G_PI);
            cairo_fill(c);
            break;
        case 2:
            if (integer(l,"barChart") && slide_bars(c,p,l)) break;
            if (field(l, "tableCols") && slide_table(c, p, l)) break;
            if (slide_color(l, "fill", NULL)) {
                cairo_rectangle(c, x, y, w, h);
                cairo_fill(c);
            }
            slide_label(c, p, l, str(l, "text"), x, y, w, h, FALSE);
            break;
        case 3:
            slide_label(c, p, l, str(l, "text"), x, y, w, MAX(0, h - 2), FALSE);
            color(c, slide_color(l, "ink", inks[paper]));
            cairo_set_line_width(c, 1);
            cairo_move_to(c, x, y + h);
            cairo_line_to(c, x + w, y + h);
            cairo_stroke(c);
            break;
        case 5:
            slide_line_draw(c, l, x, y, w, h);
            break;
        case 6:
            if (slide_poly_path(c, l, x, y, w, h)) {
                color(c, slide_color(l, "fill", tones[paper]));
                cairo_fill_preserve(c);
                const char *stroke = slide_color(l, "stroke", NULL);
                if (stroke) {
                    color(c, stroke);
                    cairo_set_line_width(c, MAX(.25, field(l, "strokeWidth") ? val(l, "strokeWidth") : 1));
                    cairo_stroke(c);
                } else {
                    cairo_new_path(c);
                }
            }
            if (str(l, "text") && *str(l, "text"))
                slide_label(c, p, l, str(l, "text"), x + 6, y + 4, MAX(0, w - 12), MAX(0, h - 8), FALSE);
            break;
        }
        if (alpha < 0.999) {
            cairo_pop_group_to_source(c);
            cairo_paint_with_alpha(c, alpha);
        }
        cairo_restore(c);
        if ((int)i == selected) {
            cairo_save(c);
            cairo_rectangle(c, x - 3, y - 3, w + 6, h + 6);
            if (integer(l,"locked")) cairo_set_source_rgb(c,.92,.46,.15);
            else cairo_set_source_rgb(c, .26, .56, .98);
            cairo_set_line_width(c, 2);
            cairo_stroke(c);
            cairo_rectangle(c, x + w - 3, y + h - 3, 10, 10);
            cairo_fill(c);
            cairo_restore(c);
        }
    }
}
static void paint_layers(cairo_t *c, J *p, int paper, int selected) {
    paint_layer_range(c, p, paper, selected, 0, len(field(p, "layers")));
}
// Count physical pages and draw only the requested page. Explicit breaks are separate model pages.
#include "caret.h"
static char *expand_hf_tokens(const char *raw, int page_num, int total_pages) {
    if (!raw || !*raw) return g_strdup("");
    g_autoptr(GString) gs = g_string_new(raw);
    S(pn) = F("%d", page_num);
    S(pt) = F("%d", total_pages);
    g_string_replace(gs, "{{page}}", pn, 0);
    g_string_replace(gs, "{{total}}", pt, 0);
    return g_strdup(gs->str);
}
static int page_layout(cairo_t *c, J *root, int index, int target, int selected, PageCaret *caret) {
    J *p = at(field(root, "pages"), index);
    int paper = integer(p, "paper"), face = integer(p, "font"), kind = integer(root, "kind");
    int w=page_dimension(root,p,0), h=page_dimension(root,p,1);
    double m=page_inset(root,p);
    cairo_save(c);
    cairo_rectangle(c, 0, 0, w, h);
    cairo_clip(c);
    color(c,slide_color(p,"slideBackground",fills[paper]));
    cairo_paint(c);
    if (paper >= 5) {
        cairo_set_source_rgba(c, .23, .34, .52, .16);
        cairo_set_line_width(c, .65);
        for (double y = m; y < h - m; y += 22) {
            if (paper == 5) {
                cairo_move_to(c, m, y);
                cairo_line_to(c, w - m, y);
                cairo_stroke(c);
            } else
                for (double x = m; x < w - m; x += 22)
                    cairo_rectangle(c, x, y, 1.5, 1.5);
        }
        cairo_fill(c);
    }
    if (kind == SLIDES && (integer(p, "slideLayout") || slide_import_body(c, p) || !*str(p, "body"))) {
        if (integer(p, "slideLayout")) slide_preset(c, p, w, h);
        paint_layers(c, p, paper, selected);
        cairo_restore(c);
        return 1;
    }
    if (kind == SHEET) {
        int count = sheet_draw(c, field(root, "pages"), p, w, h, paper, target);
        cairo_restore(c);
        return count;
    }
    color(c, tones[paper]);
    if (kind == DOCUMENT && field(p, "header") && *str(p, "header")) {
        S(hdr) = expand_hf_tokens(str(p, "header"), index + 1, (int)len(field(root, "pages")));
        typeset(c, hdr, face, 10, m, m * .4, w - 2 * m, TRUE);
    } else if (kind != ART)
        cairo_rectangle(c, m, m * .55, MIN(w, h) * .085, 4);
    cairo_fill(c);
    double y = m;
    int part = 0;
    gboolean poster = kind == SLIDES || kind == ART;
    const char *source = str(p, "body");
    g_auto(GStrv) lines = g_strsplit(*source ? source : " ", "\n", -1);
    g_autoptr(PangoLayout) l = pango_cairo_create_layout(c);
    cairo_font_options_t *options = cairo_font_options_create();
    cairo_font_options_set_hint_metrics(options, CAIRO_HINT_METRICS_OFF);
    pango_cairo_context_set_font_options(pango_layout_get_context(l), options);
    cairo_font_options_destroy(options);
    pango_layout_set_width(l, (w - 2 * m) * PANGO_SCALE);
    pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
    if (kind == DOCUMENT)
        pango_cairo_context_set_shape_renderer(pango_layout_get_context(l), inline_render, NULL, NULL);
    for (char **row = lines; *row; row++) {
        const char *text = *row;
        if (kind == DOCUMENT && table_row(c, text, m, w - 2 * m, h, &y, &part, target, paper, face))
            continue;
        int align = 0; // 0=left, 1=center, 2=right, 3=justify
        if (g_str_has_prefix(text, "^c ")) { align = 1; text += 3; }
        else if (g_str_has_prefix(text, "^r ")) { align = 2; text += 3; }
        else if (g_str_has_prefix(text, "^j ")) { align = 3; text += 3; }
        else if (g_str_has_prefix(text, "^l ")) { align = 0; text += 3; }
        int level = g_str_has_prefix(text, "# ") ? 1 : g_str_has_prefix(text, "## ") ? 2 : 0;
        if (level)
            text += level + 1;
        S(item) = g_str_has_prefix(text, "- ") ? F("•   %s", text + 2) : g_strdup(text);
        S(markup) = rich(item);
        double size = poster ? (level == 1   ? MIN(w, h) * .083
                                : level == 2 ? 18
                                             : 21)
                             : (level == 1   ? 31
                                : level == 2 ? 17
                                             : 12.5);
        font(l, face, size, level != 0);
        pango_layout_set_alignment(l, align == 1 ? PANGO_ALIGN_CENTER : align == 2 ? PANGO_ALIGN_RIGHT : PANGO_ALIGN_LEFT);
        pango_layout_set_justify(l, align == 3);
        if (kind == DOCUMENT && strstr(markup, "[[image:"))
            inline_layout(l, p, markup, w - 2 * m, h - 2 * m - size * .25);
        else
            pango_layout_set_markup(l, markup, -1);
        color(c, level == 2 ? tones[paper] : inks[paper]);
        g_autofree int *offset = caret ? page_offsets(*row, pango_layout_get_text(l), text - *row) : NULL;
        for (GSList *it = pango_layout_get_lines_readonly(l); it; it = it->next) {
            PangoLayoutLine *line = it->data;
            PangoRectangle logical;
            pango_layout_line_get_extents(line, NULL, &logical);
            double line_w = logical.width / (double)PANGO_SCALE;
            double box_w = w - 2 * m;
            double lx = m + (align == 1 ? (box_w - line_w) / 2 : align == 2 ? (box_w - line_w) : 0);
            double step = logical.height / (double)PANGO_SCALE + size * .25;
            if (y + step > h - m) {
                part++;
                y = m;
            }
            if (caret)
                page_line(c, caret, line, offset, row - lines, part, target, lx, y, step);
            if (part == target) {
                cairo_move_to(c, lx, y - logical.y / (double)PANGO_SCALE);
                pango_cairo_show_layout_line(c, line);
            }
            y += step;
        }
        pango_layout_set_alignment(l, PANGO_ALIGN_LEFT);
        pango_layout_set_justify(l, FALSE);
        y += level ? 7 : 1;
    }
    if (target == 0)
        paint_layers(c, p, paper, selected);
    if (kind != ART) {
        S(num) = part ? F("%d · %d", index + 1, target + 1) : F("%02d", index + 1);
        color(c, tones[paper]);
        if (kind == DOCUMENT && field(p, "footer")) {
            S(ftr) = expand_hf_tokens(str(p, "footer"), index + 1, (int)len(field(root, "pages")));
            typeset(c, ftr, face, 10, m, h - m * .62, w - 2 * m - 45, FALSE);
        }
        typeset(c, num, 0, 10, w - m - 23, h - m * .62, 62, TRUE);
    }
    cairo_restore(c);
    return part + 1;
}
static int draw_page(cairo_t *c, J *root, int index, int target, int selected) {
    return page_layout(c, root, index, target, selected, NULL);
}
#include "slide_motion.h"
static void preview_draw(GtkDrawingArea *a, cairo_t *c, int width, int height, void *data) {
    Studio *s = data;
    double w=page_dimension(s->root,s->p,0), h=page_dimension(s->root,s->p,1);
    double margin = s->present || s->d->s->zen ? 0 : 26;
    s->scale = MAX(.01, MIN((width - margin) / w, (height - margin) / h));
    s->x0 = (width - w * s->scale) / 2;
    s->y0 = (height - h * s->scale) / 2;
    cairo_translate(c, s->x0, s->y0);
    cairo_scale(c, s->scale, s->scale);
    if (s->kind == SLIDES) {
        SlideMotion *motion = g_object_get_data(G_OBJECT(a), "slide-motion");
        if (motion) {
            slide_frame_draw(c, motion);
            return;
        }
    }
    PageCaret cursor = {.physical = -1};
    gboolean editing = s->kind == DOCUMENT && !s->present && gtk_widget_has_focus(s->body);
    if (editing) {
        GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(s->body));
        GtkTextIter start, end;
        gtk_text_buffer_get_selection_bounds(buffer, &start, &end);
        cursor.row = gtk_text_iter_get_line(&start);
        cursor.byte = gtk_text_iter_get_line_index(&start);
        cursor.end_row = gtk_text_iter_get_line(&end);
        cursor.end_byte = gtk_text_iter_get_line_index(&end);
    }
    s->parts = page_layout(c, s->root, s->index, s->part, s->present || s->d->s->zen ? -1 : s->selected,
                           editing ? &cursor : NULL);
    if (editing && s->follow_cursor && cursor.physical >= 0 && cursor.physical != s->part) {
        s->part = cursor.physical;
        page_layout(c, s->root, s->index, s->part, s->selected, &cursor);
    }
    int step=integer(s->p,"gridStep");
    if (step>0 && !s->present && !s->d->s->zen) {
        cairo_save(c);
        cairo_set_line_width(c,1/s->scale);
        for (int axis=0;axis<2;axis++) {
            for (int pos=step;pos<(axis?h:w);pos+=step) {
                cairo_set_source_rgba(c,.32,.52,.85,.28);
                cairo_move_to(c,axis?0:pos,axis?pos:0);
                cairo_line_to(c,axis?w:pos,axis?pos:h);
                cairo_stroke(c);
                if (pos%(step*MAX(1,(int)ceil(50./step)))==0) {
                    S(value)=F("%d",pos);
                    cairo_set_source_rgba(c,.25,.48,.8,.98);
                    typeset(c,value,0,10,axis?2:pos+1,axis?pos:1,42,FALSE);
                }
            }
        }
        cairo_restore(c);
    }
    if (!s->present && !s->d->s->zen && (s->guide_x >= 0 || s->guide_y >= 0)) {
        cairo_save(c);
        cairo_set_source_rgba(c, .9, .28, .52, .92);
        cairo_set_line_width(c, 1 / s->scale);
        if (s->guide_x >= 0) {
            cairo_move_to(c, s->guide_x, 0);
            cairo_line_to(c, s->guide_x, h);
            cairo_stroke(c);
        }
        if (s->guide_y >= 0) {
            cairo_move_to(c, 0, s->guide_y);
            cairo_line_to(c, w, s->guide_y);
            cairo_stroke(c);
        }
        cairo_restore(c);
    }
    if (!s->present && !s->d->s->zen) {
        cairo_save(c);
        cairo_set_source_rgba(c, .15, .55, .95, .82);
        cairo_set_line_width(c, 1.4 / s->scale);
        if (field(s->p, "guideX")) {
            double gx = val(s->p, "guideX");
            cairo_move_to(c, gx, 0);
            cairo_line_to(c, gx, h);
            cairo_stroke(c);
        }
        if (field(s->p, "guideY")) {
            double gy = val(s->p, "guideY");
            cairo_move_to(c, 0, gy);
            cairo_line_to(c, w, gy);
            cairo_stroke(c);
        }
        cairo_restore(c);
    }
    s->follow_cursor = FALSE;
    if (s->part >= s->parts) {
        s->part = s->parts - 1;
        draw_page(c, s->root, s->index, s->part, -1);
    }
}
typedef struct {
    GOutputStream *out;
} Sink;
static cairo_status_t send_bytes(void *data, const unsigned char *p, unsigned int n) {
    Sink *s = data;
    return g_output_stream_write_all(s->out, p, n, NULL, NULL, NULL) ? CAIRO_STATUS_SUCCESS
                                                                     : CAIRO_STATUS_WRITE_ERROR;
}
static gboolean author_export(J *root, int index, int type, const char *path) {
    if (!valid_project(root))
        return FALSE;
    g_autoptr(GFile) f = g_file_new_for_path(path);
    g_autoptr(GFileOutputStream) o = g_file_create(f, G_FILE_CREATE_PRIVATE, NULL, NULL);
    if (!o)
        return FALSE;
    Sink sink = {G_OUTPUT_STREAM(o)};
    J *page=at(field(root,"pages"),index);
    int w=page_dimension(root,page,0), h=page_dimension(root,page,1);
    gboolean ok = TRUE;
    if (type==8) {
        cairo_surface_t *surface=cairo_svg_surface_create_for_stream(send_bytes,&sink,w,h);
        cairo_t *cr=cairo_create(surface);
        draw_page(cr,root,index,0,-1);
        ok=cairo_status(cr)==CAIRO_STATUS_SUCCESS;
        cairo_destroy(cr);
        cairo_surface_finish(surface);
        ok=ok && cairo_surface_status(surface)==CAIRO_STATUS_SUCCESS;
        cairo_surface_destroy(surface);
    } else if (type <= 1) {
        cairo_surface_t *surface = type ? cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w * 2, h * 2)
                                        : cairo_pdf_surface_create_for_stream(send_bytes, &sink, w, h);
        cairo_t *c = cairo_create(surface);
        if (type) {
            cairo_scale(c, 2, 2);
            draw_page(c, root, index, 0, -1);
            ok = cairo_surface_write_to_png_stream(surface, send_bytes, &sink) == CAIRO_STATUS_SUCCESS;
        } else
            for (size_t i = 0; i < len(field(root, "pages")) && ok; i++) {
                J *current=at(field(root,"pages"),i);
                cairo_pdf_surface_set_size(surface,page_dimension(root,current,0),page_dimension(root,current,1));
                int count = 1;
                for (int part = 0; part < count; part++) {
                    count = draw_page(c, root, i, part, -1);
                    cairo_show_page(c);
                    if (count > 128 || cairo_status(c) != CAIRO_STATUS_SUCCESS) {
                        ok = FALSE;
                        break;
                    }
                }
            }
        cairo_destroy(c);
        cairo_surface_finish(surface);
        ok = ok && cairo_surface_status(surface) == CAIRO_STATUS_SUCCESS;
        cairo_surface_destroy(surface);
    } else {
        GString *t = g_string_new(NULL);
        if (type == 2)
            g_string_append(t, encode(root));
        else
            for (size_t i = 0; i < len(field(root, "pages")); i++) {
                J *p = at(field(root, "pages"), i);
                if (i)
                    g_string_append(t, "\n\n---\n\n");
                g_string_append(t, str(p, type == 3 ? "body" : "notes"));
            }
        ok = send_bytes(&sink, (const unsigned char *)t->str, t->len) == CAIRO_STATUS_SUCCESS;
        g_string_free(t, TRUE);
    }
    ok = g_output_stream_close(sink.out, NULL, NULL) && ok;
    if (!ok)
        g_file_delete(f, NULL, NULL);
    return ok;
}

static gboolean author_export_png_pages(J *root, const char *dir) {
    if (!valid_project(root) || !g_path_is_absolute(dir))
        return FALSE;
    if (g_mkdir_with_parents(dir, 0700) != 0)
        return FALSE;
    J *pages = field(root, "pages");
    gboolean ok = TRUE;
    for (size_t i = 0; i < len(pages) && ok; i++) {
        J *page = at(pages, i);
        int w = page_dimension(root, page, 0), h = page_dimension(root, page, 1);
        int count = 1;
        for (int part = 0; part < count && ok; part++) {
            S(name) = count > 1 || part > 0 ? F("page-%03zu-%02d.png", i + 1, part + 1) : F("page-%03zu.png", i + 1);
            S(path) = g_build_filename(dir, name, NULL);
            g_autoptr(GFile) f = g_file_new_for_path(path);
            g_autoptr(GFileOutputStream) o = g_file_create(f, G_FILE_CREATE_PRIVATE, NULL, NULL);
            if (!o) { ok = FALSE; break; }
            Sink sink = {G_OUTPUT_STREAM(o)};
            cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w * 2, h * 2);
            cairo_t *c = cairo_create(surface);
            cairo_scale(c, 2, 2);
            count = draw_page(c, root, i, part, -1);
            ok = count <= 128 && cairo_surface_write_to_png_stream(surface, send_bytes, &sink) == CAIRO_STATUS_SUCCESS;
            cairo_destroy(c);
            cairo_surface_finish(surface);
            ok = ok && cairo_surface_status(surface) == CAIRO_STATUS_SUCCESS;
            cairo_surface_destroy(surface);
            ok = g_output_stream_close(sink.out, NULL, NULL) && ok;
            if (!ok) g_file_delete(f, NULL, NULL);
        }
    }
    return ok;
}

// Headless subprocess entry. Only accept validated native presentations, never
// arbitrary paths embedded in the source deck. The worker owns input and output.
int prism_slide_pdf(const char *input, const char *output) {
    S(data) = NULL;
    gsize size = 0;
    if (!g_file_get_contents(input, &data, &size, NULL))
        return FALSE;
    J *deck = parse_project(data, size);
    if (!deck)
        return FALSE;
    gboolean ok = integer(deck, "kind") == SLIDES && author_export(deck, 0, 0, output);
    json_object_put(deck);
    return ok;
}
