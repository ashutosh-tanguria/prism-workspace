#include "../ui/main.c"
#include <assert.h>
int main(void) {
    Board b = {.nodes=json_object_new_array(), .z=2};
    board_fit(&b, 820, 540);
    assert(b.z == 1 && !b.x && !b.y);
    J *n = json_tokener_parse("{\"x\":-800,\"y\":120,\"width\":240,\"height\":144}");
    push(b.nodes, n);
    push(b.nodes, json_tokener_parse("{\"x\":1100,\"y\":-480,\"prismInk\":[0,0,90,-30],\"marker\":1}"));
    BoardRect r = board_bounds(&b);
    assert(r.x == -800 && r.y == -518 && r.right == 1198 && r.bottom == 264);
    board_fit(&b, 820, 540);
    assert((r.x + b.x) * b.z >= 23.999 && (r.right + b.x) * b.z <= 844.001);
    assert((r.y + b.y) * b.z >= 23.999 && (r.bottom + b.y) * b.z <= 564.001);
    for (double z = .35; z <= 5.; z *= 2) {
        b.z = z;
        b.projection = board_projection(&b, 180, 105, 960, 720);
        BoardMap m = b.projection;
        board_map_center(&b, m.x - 680 * m.s, m.y + 192 * m.s, 960, 720);
        assert(fabs((-680 + b.x) * z - 480) < .0001);
        assert(fabs((192 + b.y) * z - 360) < .0001);
        assert(board_grip(&b, n, (b.x - 560) * z - 4, (b.y + 264) * z - 4));
        assert(!board_grip(&b, n, 480, 360));
    }
    b.item = n;
    b.ox = card_width(n);
    b.oy = card_height(n);
    board_card_resize(&b, 170, 24);
    assert(card_width(n) == 410 && card_height(n) == 168 && val(n,"x") == -800);
    board_card_resize(&b, -500, 9999);
    assert(card_width(n) == 120 && card_height(n) == 2000);
    json_object_put(b.nodes);
    puts("Fit, ink bounds, map navigation and resize passed");
}
