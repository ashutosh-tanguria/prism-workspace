#include "../ui/main.c"
#include <assert.h>
int main(void) {
    J *root = project(DOCUMENT, 0, "Before [[image:1]] after", 0);
    J *page = at(field(root, "pages"), 0);
    J *layer = json_tokener_parse("{\"type\":4,\"inline\":1,\"x\":0,\"y\":0,\"w\":80,\"h\":40,"
                                  "\"text\":\"\",\"pw\":1,\"ph\":1,\"pixels\":\"AAD//w==\"}");
    push(field(page, "layers"), layer);
    assert(valid_project(root));
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 595, 842);
    cairo_t *c = cairo_create(surface);
    int previous = 0;
    for (int i = 0; i < 2; i++) {
        assert(draw_page(c, root, 0, 0, -1) == 1);
        cairo_surface_flush(surface);
        unsigned *pixels = (unsigned *)cairo_image_surface_get_data(surface);
        int count = 0, left = 595;
        for (int y = 0; y < 842; y++)
            for (int x = 0; x < 595; x++) {
                unsigned pixel = pixels[y * 595 + x];
                if ((pixel & 0xffffff) == 0xff0000 || ((pixel >> 16 & 255) > 235 && (pixel & 255) < 90)) {
                    left = MIN(left, x);
                    count++;
                }
            }
        assert(count > 300 && left > previous + 30);
        previous = left;
        setj(page, "body", js("Much longer text now [[image:1]] end"));
    }
    cairo_destroy(c);
    cairo_surface_destroy(surface);
    json_object_put(root);
}
