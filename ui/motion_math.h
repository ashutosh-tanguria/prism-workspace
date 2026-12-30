#ifndef PRISM_MOTION_MATH_H
#define PRISM_MOTION_MATH_H
#include <math.h>
static inline double prism_motion_ease(double x) {
    x=fmin(1.,fmax(0.,x)); return x*x*(3.-2.*x);
}
/* The leading edge starts first, the trailing edge catches up; no overshoot. */
static inline void prism_motion_edges(double from_top,double from_bottom,double to_top,double to_bottom,
                                      double progress,double *top,double *bottom) {
    double lead=prism_motion_ease(progress/.76), trail=prism_motion_ease((progress-.18)/.82);
    int down=(to_top+to_bottom)>=(from_top+from_bottom);
    *top=from_top+(to_top-from_top)*(down?trail:lead);
    *bottom=from_bottom+(to_bottom-from_bottom)*(down?lead:trail);
    if (*bottom<*top) *bottom=*top;
}
#endif
