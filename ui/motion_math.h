#ifndef PRISM_MOTION_MATH_H
#define PRISM_MOTION_MATH_H
#include <math.h>
static inline double prism_motion_ease(double x) {
    x=fmin(1.,fmax(0.,x)); return x*x*(3.-2.*x);
}
// Underdamped unit step with a short envelope to land exactly at rest.
// Both edges are retargeted from their last displayed positions on interruption.
static inline double prism_edge_spring(double t) {
    if (t <= 0) return 0;
    if (t >= 1) return 1;
    double x = t * 7.6;
    return 1 - exp(-x) * (cos(x) + sin(x)) * (1 - prism_motion_ease((t - .72) / .28));
}
static inline void prism_motion_edges(double from_top,double from_bottom,double to_top,double to_bottom,
                                      double progress,double *top,double *bottom) {
    double lead=prism_edge_spring(progress/.86), trail=prism_edge_spring((progress-.13)/.87);
    int down=(to_top+to_bottom)>=(from_top+from_bottom);
    *top=from_top+(to_top-from_top)*(down?trail:lead);
    *bottom=from_bottom+(to_bottom-from_bottom)*(down?lead:trail);
    if (*bottom<*top) *bottom=*top;
}
#endif
