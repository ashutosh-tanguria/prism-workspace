#include "../ui/main.c"
#include <assert.h>
int main(void) {
    J *root = project(SHEET, 1, "Records", 0), *p = at(field(root, "pages"), 0);
    SheetView v = {.x = 1, .y = 4};
    assert(sheet_paste_values(p, 0, 0, "10\tZürich\n2\tZÜRICH north\n2\tTRUE\n\tEmpty\n012\tCode"));
    SheetView one = {.x = 0, .y = 1, .ay = 1};
    assert(sheet_format(p, &one, SHEET_BOLD) && sheet_format(p, &one, SHEET_PERCENT));
    assert(sheet_sort(p, &v, 1));
    assert(EQ(cell(p, 1, 0), "ZÜRICH north") && EQ(cell_kind(p, 1, 1), "boolean"));
    assert(EQ(cell(p, 0, 2), "10") && EQ(cell_kind(p, 0, 3), "text") && !*cell(p, 0, 4));
    assert(cell_style(p, 0, 0) == 9 && cell_style(p, 0, 1) == 0);
    assert(sheet_filter(p, &v, "zürich", v.rows) == 2 && v.rows[0] == 0 && v.rows[1] == 2);
    v.matches = 2;
    v.y = 1;
    S(copy) = sheet_tsv(p, &v);
    assert(EQ(copy, "200.00%\tZÜRICH north\n10\tZürich"));
    assert(!sheet_sort(p, &v, -1));
    v.matches = 0;
    v.y = 4;
    assert(sheet_sort(p, &v, -1) && EQ(cell(p, 0, 0), "012") && EQ(cell(p, 0, 1), "10"));
    sheet_set(p, 1, 1, "=A2+1");
    assert(!sheet_sort(p, &v, 1) && EQ(cell(p, 1, 1), "=A2+1"));
    assert(valid_project(root));
    sheet_set(p, 0, 2, "");
    assert(valid_project(root) && !cell_style(p, 0, 2));
    S(feb) = sheet_date(59.5, FALSE), *leap = sheet_date(60, FALSE), *march = sheet_date(61, FALSE);
    S(mac) = sheet_date(0, TRUE), *end = sheet_date(2957003, TRUE);
    assert(EQ(feb, "1900-02-28") && EQ(leap, "1900-02-29") && EQ(march, "1900-03-01"));
    assert(EQ(mac, "1904-01-01") && EQ(end, "9999-12-31"));
    assert(sheet_format(p, &one, SHEET_DATE) && (cell_style(p, 0, 1) & 12) == SHEET_DATE);
    assert(valid_project(root));
    setj(field(p, "cellStyles"), "A1", jd(16));
    assert(!valid_project(root));
    json_object_put(root);
}
