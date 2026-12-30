#include "../ui/main.c"
#include <assert.h>
int main(void) {
    Board b = {0};
    b.root = json_tokener_parse("{\"nodes\":[{\"id\":\"a\",\"file\":\"/missing.pdf\",\"prismPage\":3,\"x\":80}],\"edges\":[{\"fromNode\":\"a\",\"toNode\":\"b\"}]}");
    b.nodes = field(b.root, "nodes");
    S(pdf) = g_canonicalize_filename("replacement.PDF", NULL);
    S(image) = g_canonicalize_filename("replacement.png", NULL);
    assert(g_file_set_contents(pdf, "synthetic", -1, NULL));
    assert(g_file_set_contents(image, "synthetic", -1, NULL));
    assert(card_paged("deck.PpTx") && card_paged(pdf) && !card_paged(image));
    assert(!card_replace(&b, "other", "/missing.pdf", pdf));
    assert(!card_replace(&b, "a", "/missing.pdf", "/nonexistent"));
    assert(card_replace(&b, "a", "/missing.pdf", pdf));
    assert(!card_replace(&b, "a", "/missing.pdf", image));
    J *n = card_find(&b, "a");
    assert(card_page(n) == 3 && val(n, "x") == 80 && EQ(str(n, "file"), pdf));
    assert(EQ(str(at(field(b.root, "edges"), 0), "fromNode"), "a"));
    b.previews[0].path = pdf;
    b.previews[0].page = 3;
    assert(board_preview(&b, pdf, 3) && !board_preview(&b, pdf, 1));
    assert(card_replace(&b, "a", pdf, image) && card_page(n) == 0);
    assert(b.undo.length == 2);
    J *prior = json_tokener_parse(g_queue_peek_head(&b.undo));
    assert(card_page(at(field(prior, "nodes"), 0)) == 3);
    json_object_put(prior);
    setj(n, "prismPage", jd(2.5));
    assert(!card_page(n));
    setj(n, "prismPage", jd(1000001));
    assert(!card_page(n));
    g_queue_clear_full(&b.undo, g_free);
    json_object_put(b.root);
    puts("Card relink, page references, cache isolation and undo passed");
}
