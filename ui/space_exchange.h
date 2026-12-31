static void import_space_ready(Doc *d, const char *folder) {
    S(path) = g_build_filename(folder,"space.json",NULL);
    S(data) = NULL;
    if (!g_file_get_contents(path,&data,NULL,NULL)) {
        msg(d->s,"Cannot read extracted Space");
        return;
    }
    S(base) = g_path_get_basename(d->path);
    S(id) = g_uuid_string_random();
    S(key) = F("Space:%s · %.8s",base,id);
    if (!put(key,data)) { msg(d->s,"Cannot save imported Space"); return; }
    board_open(d->s,key);
}
static void import_space(W *w, Doc *d) {
    S(root) = g_build_filename(g_get_user_data_dir(),"prism","space-imports",NULL);
    if (g_mkdir_with_parents(root,0700)) { msg(d->s,"Cannot create private library"); return; }
    S(id) = g_uuid_string_random();
    S(dest) = g_build_filename(root,id,NULL);
    job(d->s,d,"space-unpack",dest,(char *[]){d->path,NULL},import_space_ready);
}
