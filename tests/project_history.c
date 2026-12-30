#include "../ui/main.c"
#include <assert.h>

int main(void) {
    Studio *s = g_new0(Studio, 1);
    s->root = project(DOCUMENT, 0, "初稿", 0);
    s->pages = field(s->root, "pages");
    s->p = at(s->pages, 0);
    J *l = json_tokener_parse("{\"type\":4,\"pw\":256,\"ph\":256,\"x\":1,\"y\":2,\"w\":10,\"h\":10,\"text\":\"\"}");
    g_autofree guchar *raw = g_malloc0(256 * 256 * 4);
    S(pixels) = g_base64_encode(raw, 256 * 256 * 4);
    setj(l, "pixels", js(pixels));
    push(field(s->p, "layers"), l);
    remember_state(s);
    setj(s->p, "body", js("初稿 文書 🪐"));
    remember_state(s);
    assert(edit_size(s->undo.head->data) < 100);
    assert(replay_edit(s, TRUE) && EQ(str(s->p, "body"), "初稿"));
    remember_state(s);
    assert(replay_edit(s, FALSE) && EQ(str(s->p, "body"), "初稿 文書 🪐"));
    push(s->pages, new_page("Second", 2));
    s->index = 1;
    assert(replay_edit(s, TRUE) && s->index == 0 && len(s->pages) == 1);
    assert(replay_edit(s, FALSE) && s->index == 1 && EQ(str(s->p, "body"), "Second"));
    assert(replay_edit(s, TRUE));
    setj(s->p, "notes", js("fork"));
    assert(!replay_edit(s, FALSE));
    for (int i = 0; i < 150; i++) {
        setj(s->p, "paper", jd(i % 7));
        remember_state(s);
    }
    assert(s->undo.length == 128);
    studio_free(s);
    puts("Project history passed");
}
