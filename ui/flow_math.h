#ifndef PRISM_FLOW_MATH_H
#define PRISM_FLOW_MATH_H
#include <math.h>
/* Pure geometry: one prefix offset per row, independent of the UI toolkit. */
static inline double prism_clamp(double x, double lo, double hi) {
    return fmin(fmax(x, lo), fmax(lo, hi));
}
static inline double prism_page_height(double ratio, double cell, double viewport, double zoom, int fit_width) {
    if (!isfinite(ratio) || ratio < .001 || ratio > 1000.) ratio = .707;
    double base = cell / ratio;
    if (!fit_width) base = fmin(base, viewport);
    return fmax(1., base * zoom);
}
static inline int prism_row_at(const double *offsets, int rows, double y) {
    if (rows <= 0) return 0;
    int lo = 0, hi = rows;
    while (lo + 1 < hi) {
        int mid = lo + (hi - lo) / 2;
        if (offsets[mid] <= y) lo = mid; else hi = mid;
    }
    return lo;
}
// Select the largest visible row, excluding the fixed page gutters.
static inline int prism_visible_row(const double *offsets, int rows, double top, double height) {
    int best = prism_row_at(offsets, rows, top);
    double visible = 0.;
    for (int i = best; i < rows && offsets[i] < top + height; i++) {
        double extent = fmin(offsets[i+1]-6., top+height) - fmax(top, offsets[i]+6.);
        if (extent > visible) { best = i; visible = extent; }
    }
    return best;
}
static inline double prism_anchored_offset(double old_offset, double anchor, double scale, double limit) {
    return prism_clamp((old_offset + anchor) * scale - anchor, 0., limit);
}
#endif
