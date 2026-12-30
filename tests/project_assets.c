#include "../ui/main.c"
#include <assert.h>

static void run_sql(const char *query) {
    assert(sqlite3_exec(db, query, NULL, NULL, NULL) == SQLITE_OK);
}
static int scalar(const char *query) {
    sqlite3_stmt *stmt = NULL;
    assert(sqlite3_prepare_v2(db, query, -1, &stmt, NULL) == SQLITE_OK);
    assert(sqlite3_step(stmt) == SQLITE_ROW);
    int value = sqlite3_column_int(stmt, 0);
    sqlite3_finalize(stmt);
    return value;
}
int main(void) {
    assert(sqlite3_open(":memory:", &db) == SQLITE_OK);
    run_sql("CREATE TABLE state(k TEXT PRIMARY KEY,v TEXT,t INTEGER)");
    assert(project_recovery_init());
    J *root = project(SLIDES, 2, "Illustration", 0), *page = at(field(root, "pages"), 0);
    J *picture = json_tokener_parse("{\"type\":4,\"pw\":256,\"ph\":256,\"x\":1,\"y\":2,\"w\":10,\"h\":10,\"text\":\"\"}");
    g_autofree guchar *raw = g_malloc0(256 * 256 * 4);
    S(pixels) = g_base64_encode(raw, 256 * 256 * 4);
    setj(picture, "pixels", js(pixels));
    push(field(page, "layers"), picture);
    push(field(page, "layers"), json_tokener_parse(encode(picture)));
    S(first) = NULL;
    S(second) = NULL;
    assert(save_manifest("Project:a", root, &first));
    assert(save_manifest("Project:b", root, &second));
    assert(strlen(first) < 1024 && !parse_project(first, strlen(first)));
    assert(scalar("SELECT COUNT(*) FROM project_assets") == 1);
    assert(scalar("SELECT COUNT(*) FROM project_refs") == 2);
    assert(scalar("SELECT length(z) FROM project_assets") < 4000);
    J *expanded = decode_project(first, strlen(first), expand_assets);
    assert(expanded && json_object_equal(root, expanded));
    json_object_put(expanded);
    run_sql("DELETE FROM state WHERE k='Project:b'");
    setj(page, "layers", json_object_new_array());
    assert(save_manifest("Project:a", root, &first));
    S(prior) = project_previous("Project:a");
    expanded = decode_project(prior, strlen(prior), expand_assets);
    assert(expanded && EQ(prior, second));
    json_object_put(expanded);
    setj(page, "body", js("latest"));
    assert(!save_manifest("Project:a", root, &second));
    assert(scalar("SELECT COUNT(*) FROM project_assets") == 1);
    assert(save_manifest("Project:a", root, &first));
    assert(scalar("SELECT COUNT(*) FROM project_assets") == 0);
    assert(!decode_project(prior, strlen(prior), expand_assets));
    setj(page, "layers", json_object_new_array());
    push(field(page, "layers"), json_tokener_parse("{\"type\":4,\"pw\":1,\"ph\":1,\"x\":1,\"y\":2,\"w\":10,\"h\":10,\"text\":\"\",\"pixels\":\"AAAAAA==\"}"));
    run_sql("CREATE TRIGGER abort_link BEFORE INSERT ON project_refs BEGIN SELECT RAISE(ABORT,'simulate failure'); END;");
    assert(!save_manifest("Project:a", root, &first));
    S(check) = get("Project:a", NULL);
    assert(EQ(check, first) && scalar("SELECT COUNT(*) FROM project_assets") == 0);
    run_sql("DROP TRIGGER abort_link");
    assert(save_manifest("Project:a", root, &first));
    run_sql("UPDATE project_assets SET z=x'00'");
    assert(!decode_project(first, strlen(first), expand_assets));
    run_sql("DELETE FROM state");
    assert(scalar("SELECT COUNT(*) FROM project_assets") == 0);
    json_object_put(root);
    assert(sqlite3_close(db) == SQLITE_OK);
    puts("Shared assets passed");
}
