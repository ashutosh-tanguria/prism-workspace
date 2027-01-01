#include "../ui/main.c"
#include <assert.h>
int main(void) {
    J *root = project(DOCUMENT, 0, "Before [[image:1]] after", 0);
    J *page = at(field(root, "pages"), 0);
    J *layer = json_tokener_parse("{\"type\":4,\"inline\":1,\"x\":0,\"y\":0,\"w\":80,\"h\":40,"
                                  "\"text\":\"\",\"pw\":1,\"ph\":1,\"pixels\":\"AAD//w==\"}");
    push(field(page, "layers"), layer);
    setj(layer,"opacity",jd(60));
    setj(layer,"frameRotation",jd(45));
    setj(layer,"mask",jd(2));
    assert(valid_project(root));
    json_object_object_del(layer,"opacity");
    json_object_object_del(layer,"mask");
    json_object_object_del(layer,"frameRotation");
    S(markup) = rich("**//__~~π & <text>~~__//**");
    assert(EQ(markup,"<b><i><u><s>π &amp; &lt;text&gt;</s></u></i></b>"));
    S(title) = paragraph_style("^c ## Notes","# ");
    assert(EQ(title,"^c # Notes"));
    S(plain) = paragraph_style(title,"# ");
    assert(EQ(plain,"^c Notes"));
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
    setj(page, "body", js("# Тест π\n**Bold** after\n|Column|Value|"));
    PageCaret pick = {.picking = TRUE, .x = 51, .y = 52, .distance = G_MAXDOUBLE};
    page_layout(c, root, 0, 0, -1, &pick);
    assert(pick.row == 0 && pick.byte == 2);
    PageCaret caret = {.row = 1, .byte = 3, .end_row = 1, .end_byte = 3, .physical = -1};
    page_layout(c, root, 0, 0, -1, &caret);
    assert(caret.physical == 0);
    g_autofree int *map = page_offsets("**Bold** π", "Bold π", 0);
    assert(map[0] == 2 && map[4] == 8 && map[7] == 11);
    cairo_destroy(c);
    cairo_surface_destroy(surface);
    json_object_put(root);
}
