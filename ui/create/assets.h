// Private SQLite representation only. Portable files and worker requests always
// carry complete v1 pixels. A file supplied by a user cannot resolve local IDs.
static void free_asset_id(J *object, void *id) { g_free(id); }
static const char *asset_id(J *pixels) {
    char *id = json_object_get_userdata(pixels);
    if (!id) {
        id = g_compute_checksum_for_string(G_CHECKSUM_SHA256, json_object_get_string(pixels),
                                           json_object_get_string_len(pixels));
        json_object_set_userdata(pixels, id, free_asset_id);
    }
    return id;
}

static gboolean store_asset(const char *id, J *pixels) {
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(db, "SELECT 1 FROM project_assets WHERE id=?1", -1, &q, NULL))
        return FALSE;
    sqlite3_bind_text(q, 1, id, -1, SQLITE_STATIC);
    int result = sqlite3_step(q);
    sqlite3_finalize(q);
    if (result != SQLITE_DONE)
        return result == SQLITE_ROW;
    gsize size, used, written;
    g_autofree guchar *raw = g_base64_decode(json_object_get_string(pixels), &size);
    if (!size || size > 4194304)
        return FALSE;
    g_autoptr(GZlibCompressor) zip = g_zlib_compressor_new(G_ZLIB_COMPRESSOR_FORMAT_ZLIB, 3);
    gsize capacity = size + size / 8 + 1024;
    g_autofree guchar *bytes = g_malloc(capacity);
    if (g_converter_convert(G_CONVERTER(zip), raw, size, bytes, capacity,
                            G_CONVERTER_INPUT_AT_END, &used, &written, NULL) != G_CONVERTER_FINISHED ||
        used != size)
        return FALSE;
    if (sqlite3_prepare_v2(db, "INSERT INTO project_assets VALUES(?1,?2)", -1, &q, NULL))
        return FALSE;
    sqlite3_bind_text(q, 1, id, -1, SQLITE_STATIC);
    sqlite3_bind_blob(q, 2, bytes, written, SQLITE_STATIC);
    gboolean ok = sqlite3_step(q) == SQLITE_DONE;
    sqlite3_finalize(q);
    return ok;
}

static J *read_asset(const char *id, gsize size) {
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(db, "SELECT z FROM project_assets WHERE id=?1 AND length(z)<=4720000",
                           -1, &q, NULL))
        return NULL;
    sqlite3_bind_text(q, 1, id, -1, SQLITE_STATIC);
    J *pixels = NULL;
    if (sqlite3_step(q) == SQLITE_ROW) {
        g_autoptr(GZlibDecompressor) zip = g_zlib_decompressor_new(G_ZLIB_COMPRESSOR_FORMAT_ZLIB);
        g_autofree guchar *raw = g_malloc(size + 1);
        gsize used, written, n = sqlite3_column_bytes(q, 0);
        if (n && g_converter_convert(G_CONVERTER(zip), sqlite3_column_blob(q, 0), n, raw,
                                     size + 1, G_CONVERTER_INPUT_AT_END, &used, &written,
                                     NULL) == G_CONVERTER_FINISHED && used == n && written == size) {
            S(value) = g_base64_encode(raw, size);
            pixels = js(value);
            if (!EQ(asset_id(pixels), id)) {
                json_object_put(pixels);
                pixels = NULL;
            }
        }
    }
    sqlite3_finalize(q);
    return pixels;
}

static gboolean expand_assets(J *root) {
    if (!numeric(root, "prism", 2, 2))
        return TRUE;
    setj(root, "prism", jd(1));
    if (!valid_project(root))
        return FALSE;
    gsize total = 0;
    J *pages = field(root, "pages");
    for (size_t i = 0; i < len(pages); i++) {
        J *layers = field(at(pages, i), "layers");
        for (size_t j = 0; j < len(layers); j++) {
            J *l = at(layers, j);
            if (integer(l, "type") != 4)
                continue;
            gsize size = 4 * integer(l, "pw") * integer(l, "ph");
            total += 4 * ((size + 2) / 3);
            if (total > PROJECT_LIMIT || strlen(str(l, "pixels")) != 64)
                return FALSE;
            J *pixels = read_asset(str(l, "pixels"), size);
            if (!pixels)
                return FALSE;
            setj(l, "pixels", pixels);
        }
    }
    return TRUE;
}

// Clone containers only. Do not mutate live layers or copy immutable pixel strings.
static J *asset_container(J *object) {
    J *copy = json_object_new_object();
    json_object_object_foreach(object, k, v) { setj(copy, k, json_object_get(v)); }
    return copy;
}
static char *asset_manifest(J *root, GHashTable *assets) {
    J *copy = asset_container(root), *pages = field(root, "pages"), *out = json_object_new_array();
    setj(copy, "pages", out);
    for (size_t i = 0; i < len(pages); i++) {
        J *p = at(pages, i), *page = asset_container(p);
        J *layers = field(p, "layers"), *objects = json_object_new_array();
        push(out, page);
        setj(page, "layers", objects);
        for (size_t j = 0; j < len(layers); j++) {
            J *l = at(layers, j);
            if (integer(l, "type") != 4) {
                push(objects, json_object_get(l));
                continue;
            }
            J *pixels = field(l, "pixels"), *object = asset_container(l);
            const char *id = asset_id(pixels);
            g_hash_table_insert(assets, (gpointer)id, pixels);
            setj(object, "pixels", js(id));
            push(objects, object);
        }
    }
    if (g_hash_table_size(assets))
        setj(copy, "prism", jd(2));
    char *manifest = g_strdup(encode(copy));
    json_object_put(copy);
    return manifest;
}

static gboolean save_manifest(const char *key, J *root, char **previous) {
    g_autoptr(GHashTable) assets = g_hash_table_new(g_str_hash, g_str_equal);
    S(data) = asset_manifest(root, assets);
    if (EQ(data, *previous))
        return TRUE;
    if (sqlite3_exec(db, "SAVEPOINT asset_save", NULL, NULL, NULL))
        return FALSE;
    gboolean ok = commit_project(key, data, *previous);
    GHashTableIter iter;
    gpointer id, pixels;
    g_hash_table_iter_init(&iter, assets);
    while (ok && g_hash_table_iter_next(&iter, &id, &pixels)) {
        sqlite3_stmt *q = NULL;
        if (!store_asset(id, pixels) ||
            sqlite3_prepare_v2(db, "INSERT INTO project_refs VALUES(?1,0,?2)", -1, &q, NULL)) {
            ok = FALSE;
            break;
        }
        sqlite3_bind_text(q, 1, key, -1, SQLITE_STATIC);
        sqlite3_bind_text(q, 2, id, -1, SQLITE_STATIC);
        ok = sqlite3_step(q) == SQLITE_DONE;
        sqlite3_finalize(q);
    }
    if (!ok || sqlite3_exec(db, "RELEASE asset_save", NULL, NULL, NULL)) {
        sqlite3_exec(db, "ROLLBACK TO asset_save; RELEASE asset_save", NULL, NULL, NULL);
        return FALSE;
    }
    g_free(*previous);
    *previous = g_steal_pointer(&data);
    return TRUE;
}
