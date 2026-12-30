#include "../ui/main.c"
#include <assert.h>
static J *roundtrip(J *root) {
    const char *data = encode(root);
    J *copy = parse_project(data, strlen(data));
    assert(copy && json_object_equal(root, copy));
    return copy;
}
int main(int argc, char **argv) {
    assert(sqlite3_open(":memory:", &db) == SQLITE_OK);
    assert(sqlite3_exec(db, "CREATE TABLE state(k TEXT PRIMARY KEY,v TEXT,t INTEGER)", NULL, NULL,
                        NULL) == SQLITE_OK);
    assert(project_recovery_init());
    assert(commit_project("Project:a", "one", NULL));
    assert(!commit_project("Project:a", "collision", NULL));
    assert(commit_project("Project:a", "two", "one"));
    assert(!commit_project("Project:a", "lost", "one"));
    S(recovered) = get("Project:a", NULL);
    assert(EQ(recovered, "two"));
    S(prior) = project_previous("Project:a");
    assert(EQ(prior, "one"));
    assert(sqlite3_exec(db, "BEGIN", NULL, NULL, NULL) == SQLITE_OK);
    assert(commit_project("Project:a", "three", "two"));
    assert(sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL) == SQLITE_OK);
    S(rolled_back) = project_previous("Project:a");
    assert(EQ(rolled_back, "one"));
    assert(sqlite3_exec(db, "DELETE FROM state", NULL, NULL, NULL) == SQLITE_OK);
    assert(!project_previous("Project:a"));
    sqlite3_close(db);
    J *r = project(SHEET, 1, "Review / 01\n• दस्तावेज़ 🪐", 0), *p = at(field(r, "pages"), 0),
      *cells = field(p, "cells");
    setj(cells, "A1", js("a,\"b\""));
    setj(cells, "B2", js("14"));
    setj(cells, "B3", js("18"));
    setj(cells, "B4", js("=B2*B3"));
    const char *functions[] = {"MIN", "MAX", "COUNT", "AVERAGE"};
    const char *answers[] = {"14", "18", "2", "16"};
    for (int n = 0; n < 4; n++) {
        S(expression) = F("=%s(B2:B3)", functions[n]);
        setj(cells, "C1", js(expression));
        S(answer) = computed(p, 2, 0);
        assert(EQ(answer, answers[n]));
    }
    json_object_put(roundtrip(r));
    assert(sheet_csv(p, "test.csv") && !sheet_csv(p, "test.csv"));
    S(csv) = NULL;
    assert(g_file_get_contents("test.csv", &csv, NULL, NULL));
    assert(g_str_has_prefix(csv, "\"a,\"\"b\"\"\"") && strstr(csv, "\n\"\",\"252\","));
    setj(cells, "D1", js("=($B$4 + SUM(B2:B3)) / 2 - 3*2"));
    setj(cells, "E1", js("=D1+1"));
    S(chain) = computed(p, 4, 0);
    assert(EQ(chain, "137"));
    setj(cells, "B2", js("16"));
    S(changed) = computed(p, 4, 0);
    assert(EQ(changed, "156"));
    setj(cells, "B2", js("=E1"));
    S(cycle) = computed(p, 4, 0);
    assert(EQ(cycle, "#CYCLE!"));
    setj(cells, "B2", js("=1/0"));
    S(divide) = computed(p, 4, 0);
    assert(EQ(divide, "#DIV/0!"));
    setj(cells, "B2", js("14"));
    sheet_set(p, 26, 3999, "3.50");
    sheet_set(p, 26, 4000, "'012");
    sheet_set(p, 26, 4001, "TRUE");
    sheet_set(p, SHEET_COLS - 1, SHEET_ROWS - 1, "=SUM($AA$4000:AA4002)+AA4002");
    S(remote) = computed(p, SHEET_COLS - 1, SHEET_ROWS - 1);
    assert(EQ(remote, "4.5"));
    sheet_set(p, 26, 3999, "=XFD1048576");
    S(loop) = computed(p, SHEET_COLS - 1, SHEET_ROWS - 1);
    assert(EQ(loop, "#CYCLE!"));
    sheet_set(p, 26, 3999, "'=1+2");
    S(literal) = computed(p, 26, 3999);
    assert(EQ(literal, "=1+2"));
    assert(valid_project(r));
    assert(!sheet_csv(p, "oversized.csv"));
    sheet_set(p, SHEET_COLS - 1, SHEET_ROWS - 1, "");
    SheetView range = {.x = 27, .y = 101, .ax = 26, .ay = 100};
    assert(sheet_paste_values(p, 26, 100, "3\t=AA101*2\r\n\tTRUE\r\n"));
    S(tsv) = sheet_tsv(p, &range);
    assert(EQ(tsv, "3\t=AA101*2\n\tTRUE") && EQ(cell_kind(p, 27, 100), "text"));
    assert(!sheet_paste_values(p, SHEET_COLS - 1, 10, "a\tb"));
    assert(!*cell(p, SHEET_COLS - 1, 10));
    S(bad) = g_strconcat(encode(r), " trailing", NULL);
    assert(!parse_project(bad, strlen(bad)));
    setj(cells, "XFE1", js("invalid"));
    assert(!valid_project(r));
    json_object_object_del(cells, "XFE1");
    setj(r, "kind", jd(2.5));
    assert(!valid_project(r));
    setj(r, "kind", jd(ART));
    J *l = json_tokener_parse("{\"type\":4,\"x\":0,\"y\":0,\"w\":100,\"h\":50,\"text\":\"\",\"pw\":1,"
                              "\"ph\":1,\"pixels\":\"AAAAAA==\"}");
    push(field(p, "layers"), l);
    json_object_put(roundtrip(r));
    setj(l, "pixels", js("!!!!!!=="));
    assert(!parse_project(encode(r), strlen(encode(r))));
    json_object_put(r);
    if (argc > 1) {
        S(data) = NULL;
        gsize size;
        assert(g_file_get_contents(argv[1], &data, &size, NULL));
        r = parse_project(data, size);
        assert(r);
        assert(author_export(r, 0, 2, "copy.prism"));
        assert(!author_export(r, 0, 2, "copy.prism"));
        S(out) = NULL;
        assert(g_file_get_contents("copy.prism", &out, &size, NULL));
        J *copy = parse_project(out, size);
        assert(copy && json_object_equal(copy, r));
        assert(author_export(copy, 0, 1, "art.png") && author_export(copy, 0, 0, "art.pdf"));
        json_object_put(copy);
        json_object_put(r);
    }
}
