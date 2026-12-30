#include <assert.h>
#include <math.h>
#include "../ui/flow_math.h"
static int eq(double a, double b) { return fabs(a-b) < 1e-6; }
int main(void) {
    assert(eq(prism_page_height(.5, 600, 800, 1, 1), 1200));
    assert(eq(prism_page_height(3, 600, 800, 1, 1), 200));
    assert(eq(prism_page_height(.5, 600, 800, 1, 0), 800));
    assert(eq(prism_page_height(3, 600, 800, .5, 1), 100));
    assert(isfinite(prism_page_height(NAN, 600, 800, 1, 1)));
    double offsets[] = {0, 1212, 1424, 1936};
    assert(prism_visible_row(offsets, 3, 1180, 220) == 1);
    assert(prism_visible_row(offsets, 3, 1180, 600) == 2);
    assert(prism_visible_row(offsets, 3, 100, 600) == 0);
    assert(prism_row_at(offsets, 3, -1) == 0);
    assert(prism_row_at(offsets, 3, 1211.9) == 0);
    assert(prism_row_at(offsets, 3, 1212) == 1);
    assert(prism_row_at(offsets, 3, 1424) == 2);
    assert(prism_row_at(offsets, 3, 9999) == 2);
    assert(eq(prism_anchored_offset(100, 50, 2, 1000), 250));
    assert(eq(prism_anchored_offset(100, 50, .5, 1000), 25));
    assert(eq(prism_anchored_offset(100, 50, 2, 80), 80));
    assert(eq(prism_anchored_offset(0, 50, .5, 1000), 0));
    assert(eq(prism_clamp(8, 0, -5), 0));
    return 0;
}
