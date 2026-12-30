#include "../ui/main.c"
#include <assert.h>

int main(void) {
    J *deck = project(SLIDES, 2, "# Quarterly review\nHighlights & next steps", 3);
    J *page = at(field(deck, "pages"), 0);
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 960, 540);
    cairo_t *context = cairo_create(surface);
    for (int mode = 1; mode <= 3; mode++) {
        setj(page, "slideLayout", jd(mode));
        assert(valid_project(deck));
        assert(draw_page(context, deck, 0, 0, -1) == 1);
        cairo_surface_flush(surface);
        const guint32 *pixels = (guint32 *)cairo_image_surface_get_data(surface);
        int first = 0, second = 0;
        for (int y = 0; y < 540; y++)
            for (int x = 0; x < 960; x++)
                if (pixels[y * 960 + x] != pixels[0]) {
                    if (mode == 3 ? x < 460 : y < (mode == 1 ? 285 : 160))
                        first++;
                    else
                        second++;
                }
        assert(first > 100 && second > 100);
    }
    setj(page, "slideLayout", jd(4));
    assert(!valid_project(deck));
    cairo_destroy(context);
    cairo_surface_destroy(surface);
    json_object_put(deck);
}
