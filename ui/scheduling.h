#ifndef PRISM_SCHEDULING_H
#define PRISM_SCHEDULING_H
#include <string.h>
/* Lower number = higher priority. One background lane leaves room for interaction. */
static inline int prism_job_priority(const char *op) {
    if (!strcmp(op,"render") || !strcmp(op,"flow-render") || !strcmp(op,"geometry")) return 0;
    if (!strcmp(op,"office") || !strcmp(op,"words") || !strcmp(op,"format-json")) return 1;
    if (!strcmp(op,"mini") || !strcmp(op,"thumbnail") || !strcmp(op,"space-mini") || !strcmp(op,"space-thumb") || !strcmp(op,"space-office")) return 3;
    return 2;
}
static inline int prism_job_admit(int running, int background, int priority) {
    return running < 2 && (priority < 2 || background < 1);
}
#endif
