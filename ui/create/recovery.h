// The previous revision changes in the same transaction as the conditional save.
// Keep it out of the workspace listing and remove it with the source project.
static gboolean project_recovery_init(void) {
    return sqlite3_exec(db,
        "CREATE TABLE IF NOT EXISTS project_assets(id TEXT PRIMARY KEY,z BLOB NOT NULL);"
        "CREATE TABLE IF NOT EXISTS project_refs(k TEXT,prior INTEGER,id TEXT,PRIMARY KEY(k,prior,id));"
        "CREATE INDEX IF NOT EXISTS project_refs_id ON project_refs(id);"
        "CREATE TRIGGER IF NOT EXISTS prism_rotate_refs AFTER UPDATE OF v ON state "
        "WHEN OLD.k GLOB 'Project:*' AND OLD.v IS NOT NEW.v "
        "BEGIN DELETE FROM project_refs WHERE k=OLD.k AND prior=1;"
        "UPDATE project_refs SET prior=1 WHERE k=OLD.k AND prior=0; END;"
        "CREATE TRIGGER IF NOT EXISTS prism_delete_refs AFTER DELETE ON state "
        "WHEN OLD.k GLOB 'Project:*' BEGIN DELETE FROM project_refs WHERE k=OLD.k; END;"
        "CREATE TRIGGER IF NOT EXISTS prism_collect_asset AFTER DELETE ON project_refs "
        "BEGIN DELETE FROM project_assets WHERE id=OLD.id AND "
        "NOT EXISTS (SELECT 1 FROM project_refs WHERE id=OLD.id); END;"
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
