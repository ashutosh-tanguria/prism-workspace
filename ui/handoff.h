// One immutable, content-bound reading snapshot per explicit send. Only plain
// freehand geometry crosses the boundary. Never deserialize remote tool objects.
typedef struct {
    GWeakRef panel, root;
    char *path, *version;
    int page;
    gboolean receive;
} ReadingJob;
static void reading_job_free(gpointer data) {
    ReadingJob *j = data;
    g_weak_ref_clear(&j->panel);
    g_weak_ref_clear(&j->root);
    g_free(j->path); g_free(j->version); g_free(j);
}
static void reading_digest(GTask *task, gpointer source, gpointer data, GCancellable *cancel) {
    ReadingJob *j = data;
    g_autoptr(GChecksum) sum = g_checksum_new(G_CHECKSUM_SHA256);
    g_autoptr(GFile) file = g_file_new_for_path(j->path);
    g_autoptr(GFileInputStream) input = g_file_read(file, NULL, NULL);
    char buf[65536];
    gssize n;
    while (input && (n = g_input_stream_read(G_INPUT_STREAM(input), buf, sizeof buf, NULL, NULL)) > 0)
        g_checksum_update(sum, (guchar *)buf, n);
    g_task_return_pointer(task, input && !n ? g_strdup(g_checksum_get_string(sum)) : NULL, g_free);
}
static J *portable_lines(J *lines, gboolean importing) {
    if (!json_object_is_type(lines,json_type_array)) return NULL;
    J *out = json_object_new_array();
    size_t points = 0;
    for (size_t k=0; k<len(lines); k++) {
        J *line=at(lines,k);
        if (!json_object_is_type(line,json_type_array) || len(line)<3 || len(line)%2==0) goto invalid;
        int tool = importing ? (json_object_get_boolean(at(line,0)) ? MARK : PEN) :
            attr(line,"tool",json_object_get_int(at(line,0)) ? MARK : PEN);
        if (tool!=PEN && tool!=PENCIL && tool!=MARK) continue;
        if (importing && !json_object_is_type(at(line,0),json_type_boolean)) goto invalid;
        points += len(line)/2;
        if (points>8192) goto invalid;
        J *row=json_object_new_array();
        push(out,row);
        if (importing) {
            J *meta=json_object_new_object();
            setj(meta,"tool",json_object_new_int(tool));
            push(row,meta);
        } else push(row,json_object_new_boolean(tool==MARK));
        for (size_t i=1;i<len(line);i++) {
            double v=coord(line,i);
            if (importing && (!json_object_is_type(at(line,i),json_type_int) || v<0 || v>10000)) goto invalid;
            push(row, importing ? jd(v/10000.) : json_object_new_int(round(CLAMP(v,0,1)*10000)));
        }
    }
    return out;
invalid:
    json_object_put(out);
    return NULL;
}
static gboolean reading_import(Doc *d, const char *dir, const char *digest) {
    g_autoptr(GDir) folder = g_dir_open(dir,0,NULL);
    S(prefix)=F("PRISM-%s-",digest);
    S(path)=NULL;
    gint64 newest=-1;
    const char *name;
    GStatBuf st;
    while (folder && (name=g_dir_read_name(folder))) {
        if (!g_str_has_prefix(name,prefix) || !g_str_has_suffix(name,".prismread")) continue;
        S(candidate)=g_build_filename(dir,name,NULL);
        if (!g_lstat(candidate,&st) && S_ISREG(st.st_mode) && st.st_mtime>newest && st.st_size<=262144) {
            newest=st.st_mtime;
            g_free(path); path=g_strdup(candidate);
        }
    }
    S(raw)=NULL;
    if (!path || !g_file_get_contents(path,&raw,NULL,NULL) || g_stat(d->path,&st)) return FALSE;
    J *doc=json_tokener_parse(raw);
    if (!json_object_is_type(doc,json_type_object) || g_strcmp0(str(doc,"sha256"),digest) ||
        val(doc,"version")!=1 || val(doc,"page")<1 || val(doc,"page")>d->count) {
        if(doc) json_object_put(doc);
        return FALSE;
    }
    int page=json_object_get_int(field(doc,"page"));
    J *lines=portable_lines(field(doc,"marks"),TRUE);
    json_object_put(doc);
    if (!lines || page<1 || page>d->count) { if(lines) json_object_put(lines); return FALSE; }
    S(key)=F("ink:%s:%ld:%ld:%d",d->path,(long)st.st_size,(long)st.st_mtime,page);
    S(old)=get(key,"[]");
    gboolean conflict=len(lines) && !EQ(old,"[]");
    gboolean write=len(lines) && !conflict;
    if (write && !put(key,encode(lines))) { json_object_put(lines); return FALSE; }
    Flow *f=d->flow;
    if (write && f && f->columns) {
        Leaf *leaf=flow_leaf(f,page,FALSE);
        if (leaf) {
            if (leaf->lines) json_object_put(leaf->lines);
            leaf->lines=json_object_get(lines);
        }
        Ink *ink=d->ink;
        if (ink && ink->flow_page==page) {
            if (ink->lines) json_object_put(ink->lines);
            ink->lines=json_object_get(lines);
        }
    }
    json_object_put(lines);
    if (f && f->columns) flow_jump(f,page);
    else { d->number=page; render(d); }
    msg(d->s,conflict ? "Position restored • local ink kept, other copy in Incoming" : "Reading handoff restored");
    return TRUE;
}
static void reading_ready(GObject *source,GAsyncResult *result,gpointer user) {
    ReadingJob *j=g_task_get_task_data(G_TASK(result));
    g_autoptr(GObject) panel=g_weak_ref_get(&j->panel), root=g_weak_ref_get(&j->root);
    Link *l=panel ? g_object_get_data(panel,"link") : NULL;
    Doc *d=root ? g_object_get_data(root,"doc") : NULL;
    S(hash)=g_task_propagate_pointer(G_TASK(result),NULL);
    if (!l || !d || l->p) return;
    S(version)=etag(j->path);
    GStatBuf st;
    if (!hash || !version || g_strcmp0(version,j->version) || g_stat(j->path,&st) || !d->pdf) {
        gtk_label_set_text(GTK_LABEL(l->result),"Document changed or unavailable"); return;
    }
    if (j->receive) {
        if (reading_import(d,TXT(l->directory),hash)) gtk_popover_popdown(GTK_POPOVER(d->s->pop));
        else gtk_label_set_text(GTK_LABEL(l->result),"No matching valid handoff in this folder");
        return;
    }
    S(key)=F("ink:%s:%ld:%ld:%d",j->path,(long)st.st_size,(long)st.st_mtime,j->page);
    S(data)=get(key,"[]");
    J *lines=json_tokener_parse(data), *marks=portable_lines(lines,FALSE);
    if(lines) json_object_put(lines);
    if(!marks) { gtk_label_set_text(GTK_LABEL(l->result),"Cannot export ink • 8192 point limit"); return; }
    J *doc=json_object_new_object();
    setj(doc,"version",json_object_new_int(1)); setj(doc,"sha256",js(hash));
    setj(doc,"page",json_object_new_int(j->page)); setj(doc,"marks",marks);
    S(path)=F("%s/PRISM-%s-%ld.prismread",temp,hash,(long)g_get_real_time());
    if (g_file_set_contents(path,encode(doc),-1,NULL)) link_payload(l,path,"Send page & freehand ink");
    json_object_put(doc);
}
static void reading_prepare(W *w,Link *l) {
    g_autoptr(GObject) panel=g_weak_ref_get(&l->owner);
    Doc *d=current(l->shell);
    if (!panel || !d || !d->pdf || !d->count || l->p) return;
    ReadingJob *j=g_new0(ReadingJob,1);
    g_weak_ref_init(&j->root,d->root); g_weak_ref_init(&j->panel,panel);
    j->path=g_strdup(d->path); j->version=etag(d->path); j->page=d->number;
    j->receive=w==l->resume;
    gtk_label_set_text(GTK_LABEL(l->result),"Checking document identity…");
    g_autoptr(GTask) task=g_task_new(NULL,NULL,reading_ready,NULL);
    g_task_set_task_data(task,j,reading_job_free);
    g_task_run_in_thread(task,reading_digest);
}
