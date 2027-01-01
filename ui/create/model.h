// Authoring data has no references to GTK. Content uses points and explicit pages.
enum { DOCUMENT, SLIDES, ART, SHEET };
static const char *kinds[] = {"Document", "Presentation", "Artboard", "Spreadsheet", NULL};
static const char *layouts[] = {"A4", "Letter", "Widescreen", "Standard 4:3", "Square", "A3",
                                "A5", "Legal",  NULL};
static const int sizes[][2] = {{595, 842}, {612, 792},  {960, 540}, {800, 600},
                               {800, 800}, {842, 1191}, {420, 595}, {612, 1008}};
static const char *papers[] = {"Porcelain", "Ivory", "Burgundy", "Midnight",
                               "Forest",    "Ruled", "Dot grid", NULL};
static const char *inks[] = {"#222837", "#352726", "#fff5ee", "#f4f6ff",
                             "#f3f7eb", "#252239", "#222838"};
static const char *fills[] = {"#ffffff", "#fbf5e9", "#461f31", "#18223c",
                              "#173c37", "#fffefb", "#f6f4ef"};
static const char *tones[] = {"#355899", "#914638", "#ffbea0", "#9bbaff",
                              "#b4ebbf", "#376f81", "#80416a"};
static const char *fonts[] = {"Sans", "Serif", "Monospace", NULL};
static int integer(J *x, const char *k) { return json_object_get_int(field(x, k)); }
static J *new_page(const char *body, int paper) {
    J *p = json_object_new_object();
    setj(p, "body", js(body));
    setj(p, "notes", js(""));
    setj(p, "paper", jd(paper));
    setj(p, "font", jd(0));
    setj(p, "layers", json_object_new_array());
    setj(p, "cells", json_object_new_object());
    return p;
}
static J *project(int kind, int layout, const char *body, int paper) {
    J *o = json_object_new_object(), *pages = json_object_new_array();
    setj(o, "prism", jd(1));
    setj(o, "kind", jd(kind));
    setj(o, "layout", jd(layout));
    setj(o, "pages", pages);
    push(pages, new_page(body, paper));
    return o;
}
static int page_dimension(J *root,J *page,int axis) {
    const char *key=axis?"pageHeight":"pageWidth";
    return field(page,key)?integer(page,key):sizes[integer(root,"layout")][axis];
}
static double page_inset(J *root,J *page) {
    if (field(page,"inset")) return val(page,"inset");
    return MIN(page_dimension(root,page,0),page_dimension(root,page,1))*
        (double[]){.085,.055,.125}[integer(page,"margin")];
}
static gboolean bounded_text(J *o, const char *k, int max) {
    J *v = field(o, k);
    return json_object_is_type(v, json_type_string) && json_object_get_string_len(v) <= max &&
           g_utf8_validate(str(o, k), json_object_get_string_len(v), NULL);
}
static gboolean numeric(J *o, const char *k, double lo, double hi) {
    J *v = field(o, k);
    return (json_object_is_type(v, json_type_double) || json_object_is_type(v, json_type_int)) &&
           val(o, k) >= lo && val(o, k) <= hi;
}
enum { PROJECT_LIMIT = 32 * 1024 * 1024 };
static gboolean ordinal(J *o, const char *k, int max) {
    return numeric(o, k, 0, max) && val(o, k) == integer(o, k);
}
#include "coordinates.h"
static gboolean valid_project(J *root) {
    if (!numeric(root, "prism", 1, 1) || !ordinal(root, "kind", 3) || !ordinal(root, "layout", 7))
        return FALSE;
    if (field(root,"officeSource") && !bounded_text(root,"officeSource",PROJECT_LIMIT)) return FALSE;
    J *pages = field(root, "pages");
    if (!json_object_is_type(pages, json_type_array) || !len(pages) || len(pages) > 100)
        return FALSE;
    for (size_t i = 0; i < len(pages); i++) {
        J *p = at(pages, i);
        J *layers = field(p, "layers"), *cells = field(p, "cells");
        if (!bounded_text(p, "body", 65536) || !bounded_text(p, "notes", 16384) ||
            !ordinal(p, "paper", 6) || !ordinal(p, "font", 2) ||
            !json_object_is_type(layers, json_type_array) || len(layers) > 64 ||
            !json_object_is_type(cells, json_type_object))
            return FALSE;
        if (field(p,"gridStep") && !ordinal(p,"gridStep",160)) return FALSE;
        if ((field(p,"guideX") && !numeric(p,"guideX",0,2000)) ||
            (field(p,"guideY") && !numeric(p,"guideY",0,2000))) return FALSE;
        if (field(p,"pageWidth") || field(p,"pageHeight") || field(p,"inset")) {
            if ((integer(root,"kind")!=DOCUMENT && integer(root,"kind")!=ART) ||
                !ordinal(p,"pageWidth",1600) || integer(p,"pageWidth")<180 ||
                !ordinal(p,"pageHeight",1600) || integer(p,"pageHeight")<180 ||
                (field(p,"inset") && !numeric(p,"inset",0,MIN(integer(p,"pageWidth"),integer(p,"pageHeight"))/2.-72))) return FALSE;
        }
        if (field(p,"sourceUrl") && !bounded_text(p,"sourceUrl",2048)) return FALSE;
        if ((field(p, "header") && !bounded_text(p, "header", 512)) ||
            (field(p, "footer") && !bounded_text(p, "footer", 512)) ||
            (field(p, "transition") && !ordinal(p, "transition", 4)) ||
            (field(p, "entrance") && !ordinal(p, "entrance", 2)) ||
            (field(p, "slideLayout") && !ordinal(p, "slideLayout", 3)) ||
            (field(p, "margin") && !ordinal(p, "margin", 2)))
            return FALSE;
        if (!sheet_valid(p, cells)) return FALSE;
        for (size_t j = 0; j < len(layers); j++) {
            J *l = at(layers, j);
            if ((field(l, "shape") && !bounded_text(l, "shape", 32)) ||
                (field(l, "stroke") && !bounded_text(l, "stroke", 7)) ||
                (field(l, "strokeWidth") && !numeric(l, "strokeWidth", .1, 64)) ||
                (field(l, "flipH") && !ordinal(l, "flipH", 1)) ||
                (field(l, "flipV") && !ordinal(l, "flipV", 1)) ||
                (field(l, "rotation") && !numeric(l, "rotation", 0, 360)) ||
                (field(l, "frameRotation") && !numeric(l, "frameRotation", 0, 360)) ||
                (integer(l,"type") != 4 && field(l, "opacity") && !numeric(l, "opacity", .05, 1)) ||
                (field(l, "arrow") && !ordinal(l, "arrow", 1)) ||
                (field(l, "arrowStart") && !ordinal(l, "arrowStart", 1)) ||
                (field(l, "route") && !ordinal(l, "route", 2)) ||
                (field(l, "italic") && !ordinal(l, "italic", 1)) ||
                (field(l, "bold") && !ordinal(l, "bold", 1)) ||
                (field(l, "equation") && !ordinal(l, "equation", 1)) ||
                (field(l, "align") && !ordinal(l, "align", 2)) ||
                (field(l, "entrance") && !ordinal(l, "entrance", 2)) ||
                (field(l, "delayMs") && !ordinal(l, "delayMs", 5000)) ||
                (field(l, "durationMs") && (!ordinal(l, "durationMs", 3000) || integer(l, "durationMs") < 50)))
                return FALSE;
            if (field(l,"group") && !bounded_text(l,"group",512)) return FALSE;
            if (field(l,"locked") && ((integer(root,"kind") != ART && integer(root,"kind") != SLIDES) || !ordinal(l,"locked",1))) return FALSE;
            if (integer(l, "type") == 4) {
                if (field(l,"mask") && !ordinal(l,"mask",3)) return FALSE;
                const char *adjust[] = {"brightness","contrast","opacity","gray","leftCrop","rightCrop","topCrop","bottomCrop"};
                for (int k=0;k<8;k++)
                    if (field(l,adjust[k]) && !numeric(l,adjust[k],k<2 ? -100 : 0,100)) return FALSE;
                if (val(l,"leftCrop")+val(l,"rightCrop")>=100 || val(l,"topCrop")+val(l,"bottomCrop")>=100) return FALSE;
                if (!ordinal(l, "pw", 1024) || !ordinal(l, "ph", 1024) || !integer(l, "pw") ||
                    !integer(l, "ph") || !bounded_text(l, "pixels", 5600000))
                    return FALSE;
                const char *keys[] = {"rotation", "flip", "fade"};
                for (int z = 0; z < 3; z++)
                    if (json_object_object_get_ex(l, keys[z], NULL) && !ordinal(l, keys[z], z ? 1 : 3))
                        return FALSE;
            }
            if (!numeric(l, "x", -1200, 1600) || !numeric(l, "y", -1200, 1600) ||
                !numeric(l, "w", 1, 1600) || !numeric(l, "h", 1, 1600) || !ordinal(l, "type", 6) ||
                !bounded_text(l, "text", 4096))
                return FALSE;
        }
    }
    return strlen(encode(root)) <= PROJECT_LIMIT;
}
static J *decode_project(const char *data, gsize size, gboolean (*expand)(J *)) {
    if (!data || size > PROJECT_LIMIT || memchr(data, 0, size))
        return NULL;
    // json-c 0.18 strict mode rejects literal multibyte characters after escapes.
    // Preserve strict grammar with equivalent JSON escapes, including surrogate pairs.
    g_autoptr(GString) ascii = NULL;
    if (!g_str_is_ascii(data)) {
        if (!g_utf8_validate(data, size, NULL))
            return NULL;
        ascii = g_string_sized_new(size);
        const char *start = data;
        for (const char *cur = data; cur < data + size; cur = g_utf8_next_char(cur)) {
            if ((unsigned char)*cur < 128)
                continue;
            g_string_append_len(ascii, start, cur - start);
            gunichar ch = g_utf8_get_char(cur);
            if (ch > 0xffff) {
                ch -= 0x10000;
                g_string_append_printf(ascii, "\\u%04x", 0xd800 + (ch >> 10));
                ch = 0xdc00 + (ch & 1023);
            }
            g_string_append_printf(ascii, "\\u%04x", ch);
            start = g_utf8_next_char(cur);
        }
        g_string_append_len(ascii, start, data + size - start);
        data = ascii->str;
        size = ascii->len;
    }
    struct json_tokener *t = json_tokener_new_ex(16);
    json_tokener_set_flags(t, JSON_TOKENER_STRICT | JSON_TOKENER_VALIDATE_UTF8);
    J *root = json_tokener_parse_ex(t, data, size);
    gboolean ok =
        json_tokener_get_error(t) == json_tokener_success && json_tokener_get_parse_end(t) == size;
    json_tokener_free(t);
    if (!ok || (expand && !expand(root)) || !valid_project(root))
        goto fail;
    J *pages = field(root, "pages");
    for (size_t i = 0; i < len(pages); i++) {
        J *layers = field(at(pages, i), "layers");
        for (size_t j = 0; j < len(layers); j++) {
            J *l = at(layers, j);
            if (integer(l, "type") != 4)
                continue;
            gsize n = 4 * integer(l, "pw") * integer(l, "ph"), actual;
            const char *bytes = str(l, "pixels");
            if (strlen(bytes) != 4 * ((n + 2) / 3))
                goto fail;
            g_autofree guchar *decoded = g_base64_decode(bytes, &actual);
            if (actual != n)
                goto fail;
            S(canonical) = g_base64_encode(decoded, n);
            if (!EQ(bytes, canonical))
                goto fail;
        }
    }
    return root;
fail:
    json_object_put(root);
    return NULL;
}
static J *parse_project(const char *data, gsize size) {
    return decode_project(data, size, NULL);
}
static const char *templates[] = {
    "Blank",    "Report",     "Research paper", "Assignment", "Résumé",  "Technical guide",
    "Proposal", "Lab report", "Meeting notes",  "Letter",     "Invoice", "Newsletter",
    "Notebook", "Invitation", "Certificate",    "Pitch deck", NULL};
static const char *starters[] = {
    "",
    "# Project report\nQuarterly review   /   01\n\n## Executive summary\n**Decision requested**  •  "
    "State the question in one sentence.\n\n## Findings\n- Evidence\n- Implications\n\n## Next "
    "steps\nOwner    /    Target date",
    "# Research title\nAuthor    ·    Institution\n\n## Abstract\nResearch question, approach and "
    "principal finding.\n\n## Introduction\n\n## Methods\n\n## Results\n\n## References\n1. ",
    "# Assignment title\nCourse number   /   Student   /   Date\n\n## Question 01\n\n## Response\n\n## "
    "Sources",
    "# Your name\nDiscipline     /     Location     /     Email\n\n## Experience\n**Role, "
    "organization**     ·     Dates\n- Outcome and scope\n\n## Selected work\n\n## Education\n\n## "
    "Skills",
    "# Technical guide\nVersion 1.0\n\n## Overview\n\n## Prerequisites\n- \n\n## Procedure\n1. \n\n## "
    "Verification\n\n## Troubleshooting",
    "# Project proposal\nPrepared for   /   Prepared by\n\n## Opportunity\n\n## Scope\n\n## "
    "Deliverables\n- \n\n## Timeline and cost\n\n## Approval",
    "# Lab report\nName   /   Date   /   Group\n\n## Objective\n\n## Method\n\n## Observations\n\n## "
    "Analysis\n\n## Conclusion",
    "# Meeting notes\nDate   /   Participants\n\n## Agenda\n- \n\n## Decisions\n\n## Action items\n[ ] "
    "Task    /    Owner    /    Due",
    "**Sender**\nAddress\nDate\n\nRecipient\nAddress\n\n## Subject\nDear "
    "recipient,\n\n\nSincerely,\nName",
    "# Invoice\nNumber   /   Issue date   /   Due date\n\n## Bill to\nClient name and address\n\n## "
    "Services\nDescription      Quantity      Rate      Amount\n\n**Total due**\n\n## Payment details",
    "# Field notes\nIssue 01    /    Month\n\n## In this issue\n- \n\n## From the editor\n\n## Coming "
    "next",
    "# Notebook\nDate    /    Topic\n\n## Observations\n\n\n## Questions",
    "## YOU ARE INVITED\n\n# Open studio\n\nFriday  /  6 pm\nVenue and address\n\n**RSVP**   Contact",
    "## CERTIFICATE OF ACHIEVEMENT\n\n# Recipient name\n\nAwarded in recognition "
    "of\n\n**Achievement**\n\nDate    /    Presented by",
    "## PROJECT PROPOSAL\n\n# A better way to work\n\nThe opportunity, the idea and the next step."};
