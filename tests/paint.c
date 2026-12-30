// Native paint cost only, excluding event handling, presentation and input latency.
#include "../ui/main.c"
#include <assert.h>
int main(void) {
    gtk_init();
    assert(sqlite3_open(":memory:", &db) == SQLITE_OK);
    sqlite3_exec(db, "CREATE TABLE state(k TEXT PRIMARY KEY,v TEXT,t INTEGER)", NULL, NULL, NULL);
    active = colors[0];
    Board b = {.root = json_object_new_object(), .nodes = json_object_new_array(), .z = 1};
    setj(b.root, "nodes", b.nodes);
    for (int j = 0; j < 1000; j++) {
        J *n = json_object_new_object();
        setj(n, "text", js("Field notes • PRISM"));
        setj(n, "x", jd((j % 40) * 230));
        setj(n, "y", jd(j / 40 * 130));
        push(b.nodes, n);
    }
    W *a = g_object_ref_sink(gtk_drawing_area_new());
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1280, 720);
    cairo_t *c = cairo_create(surface);
    double total = 0, worst = 0;
    for (int j = 0; j <= 60; j++) {
        b.x = -j * 4;
        b.y = -j * 2;
        gint64 start = g_get_monotonic_time();
        cairo_save(c);
        paint_board(GTK_DRAWING_AREA(a), c, 1280, 720, &b);
        cairo_restore(c);
        cairo_surface_flush(surface);
        double ms = (g_get_monotonic_time() - start) / 1000.;
        if (j) {
            total += ms;
            worst = MAX(worst, ms);
        }
    }
    assert(cairo_status(c) == CAIRO_STATUS_SUCCESS);
    g_print("1000 cards, 60 pans, mean %.3f ms, max %.3f ms\n", total / 60, worst);
    cairo_destroy(c);
    cairo_surface_destroy(surface);
    g_object_unref(a);
    json_object_put(b.root);
    sqlite3_close(db);
}
