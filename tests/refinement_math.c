#include <assert.h>
#include <math.h>
#include "../ui/motion_math.h"
#include "../ui/scheduling.h"
static int near(double a,double b){return fabs(a-b)<1e-8;}
int main(void){
    double t,b;
    prism_motion_edges(10,40,100,130,0,&t,&b); assert(near(t,10)&&near(b,40));
    prism_motion_edges(10,40,100,130,.2,&t,&b); assert(b-t>30);
    prism_motion_edges(10,40,100,130,1,&t,&b); assert(near(t,100)&&near(b,130));
    prism_motion_edges(100,130,10,40,.2,&t,&b); assert(b-t>30);
    prism_motion_edges(10,40,100,130,.36,&t,&b); assert(b>130 && t<100);
    double start=t,end=b;
    prism_motion_edges(start,end,10,40,0,&t,&b); assert(near(t,start)&&near(b,end));
    prism_motion_edges(100,130,10,40,1,&t,&b); assert(near(t,10)&&near(b,40));
    for(int i=0;i<=100;i++){
        prism_motion_edges(40,65,8,30,i/100.,&t,&b); assert(isfinite(t)&&isfinite(b)&&b>=t);
    }
    assert(prism_job_priority("flow-render")<prism_job_priority("office"));
    assert(prism_job_priority("office")<prism_job_priority("index"));
    assert(prism_job_priority("index")<prism_job_priority("space-thumb"));
    assert(prism_job_admit(0,0,3)); assert(!prism_job_admit(1,1,3));
    assert(prism_job_admit(1,1,0)); assert(!prism_job_admit(2,0,0));
    return 0;
}
