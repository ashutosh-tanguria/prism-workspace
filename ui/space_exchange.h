static void space_remap_nodes(J *board, GHashTable *remap) {
    J *nodes = json_object_object_get(board, "nodes");
    if (!nodes || !json_object_is_type(nodes, json_type_array)) return;
    for (size_t i = 0; i < json_object_array_length(nodes); i++) {
        J *n = json_object_array_get_idx(nodes, i);
        J *ref_obj = json_object_object_get(n, "prismSubBoard");
        const char *ref = ref_obj ? json_object_get_string(ref_obj) : NULL;
        const char *mapped = ref ? g_hash_table_lookup(remap, ref) : NULL;
        if (mapped) json_object_object_add(n, "prismSubBoard", json_object_new_string(mapped));
    }
}
static void import_space_ready(Doc *d, const char *folder) {
    S(path) = g_build_filename(folder,"space.json",NULL);
    S(data) = NULL;
    if (!g_file_get_contents(path,&data,NULL,NULL)) {
        msg(d->s,"Cannot read extracted Space");
        return;
    }
    J *root = json_tokener_parse(data);
    S(base) = g_path_get_basename(d->path);
    S(id) = g_uuid_string_random();
    S(key) = F("Space:%s · %.8s",base,id);
    J *subs = root ? json_object_object_get(root, "subBoards") : NULL;
    if (subs && json_object_is_type(subs, json_type_object)) {
        g_autoptr(GHashTable) remap = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
        {
            json_object_object_foreach(subs, old_key, child) {
                (void)child;
                S(cid) = g_uuid_string_random();
                S(new_key) = F("Space:%s · sub %.8s", base, cid);
                g_hash_table_insert(remap, g_strdup(old_key), g_strdup(new_key));
            }
        }
        space_remap_nodes(root, remap);
        {
            json_object_object_foreach(subs, old_key, child) {
                const char *new_key = g_hash_table_lookup(remap, old_key);
                if (!new_key || !json_object_is_type(child, json_type_object)) continue;
                json_object_object_add(child, "parentSpace", json_object_new_string(key));
                space_remap_nodes(child, remap);
                put(new_key, json_object_to_json_string_ext(child, JSON_C_TO_STRING_PLAIN));
            }
        }
        json_object_object_del(root, "subBoards");
        if (!put(key, json_object_to_json_string_ext(root, JSON_C_TO_STRING_PLAIN))) {
            json_object_put(root);
            msg(d->s, "Cannot save imported Space");
            return;
        }
        json_object_put(root);
    } else {
        if (root) json_object_put(root);
        if (!put(key,data)) { msg(d->s,"Cannot save imported Space"); return; }
    }
    board_open(d->s,key);
}
static void import_space(W *w, Doc *d) {
    S(root) = g_build_filename(g_get_user_data_dir(),"prism","space-imports",NULL);
    if (g_mkdir_with_parents(root,0700)) { msg(d->s,"Cannot create private library"); return; }
    S(id) = g_uuid_string_random();
    S(dest) = g_build_filename(root,id,NULL);
    job(d->s,d,"space-unpack",dest,(char *[]){d->path,NULL},import_space_ready);
}
