#include "../ui/main.c"
#include <assert.h>

int main(void) {
    Ink i = {.key = "ink:notes:1:2:1"};
    ink_record(&i.undo, &i, "[1]");
    i.key = "ink:notes:1:2:2";
    ink_record(&i.undo, &i, "[2]");
    GList *first = ink_find(&i.undo, "ink:notes:1:2:1");
    assert(first && EQ((char *)first->data + strlen(first->data) + 1, "[1]"));
    assert(!ink_find(&i.undo, "ink:notes:1:3:1"));
    for (int j = 0; j < 30; j++)
        ink_record(&i.undo, &i, "[]");
    assert(i.undo.length == 24 && !ink_find(&i.undo, "ink:notes:1:2:1"));
    S(big) = g_strnfill(1 << 20, 'x');
    for (int j = 0; j < 10; j++)
        ink_record(&i.undo, &i, big);
    assert(i.undo.length == 7);
    g_queue_clear_full(&i.undo, g_free);
}
