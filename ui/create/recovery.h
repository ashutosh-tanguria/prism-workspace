// The previous revision changes in the same transaction as the conditional save.
// Keep it out of the workspace listing and remove it with the source project.
static gboolean project_recovery_init(void) {
    return sqlite3_exec(db,
        "CREATE TABLE IF NOT EXISTS project_previous(k TEXT PRIMARY KEY,v TEXT NOT NULL);"
        "CREATE TRIGGER IF NOT EXISTS prism_previous AFTER UPDATE OF v ON state "
        "WHEN OLD.k GLOB 'Project:*' AND OLD.v IS NOT NEW.v "
        "BEGIN INSERT INTO project_previous VALUES(OLD.k,OLD.v) "
        "ON CONFLICT(k) DO UPDATE SET v=excluded.v; END;"
        "CREATE TRIGGER IF NOT EXISTS prism_forget AFTER DELETE ON state "
        "WHEN OLD.k GLOB 'Project:*' "
        "BEGIN DELETE FROM project_previous WHERE k=OLD.k; END;",
        NULL, NULL, NULL) == SQLITE_OK;
}
static char *project_previous(const char *key) {
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(db, "SELECT v FROM project_previous WHERE k=?1", -1, &q, NULL))
        return NULL;
    sqlite3_bind_text(q, 1, key, -1, SQLITE_STATIC);
    char *value = sqlite3_step(q) == SQLITE_ROW
        ? g_strdup((const char *)sqlite3_column_text(q, 0)) : NULL;
    sqlite3_finalize(q);
    return value;
}
