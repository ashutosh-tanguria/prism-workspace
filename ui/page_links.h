static void follow_pdf_link(W *w,Doc *d) {
    const char *target=g_object_get_data(G_OBJECT(w),"target");
    if (target[0]=='#') {
        int n=atoi(target+1);
        Flow *f=d->flow;
        if (f && f->columns) flow_jump(f,n);
        else {d->number=n;render(d);}
    } else if (g_str_has_prefix(target,"https://") || g_str_has_prefix(target,"mailto:")) {
        gtk_show_uri(GTK_WINDOW(gtk_widget_get_root(w)),target,GDK_CURRENT_TIME);
    } else if (target[0]=='@') {
        msg(d->s,"Named destination: search bookmarks or document outline");
    }
    dismiss(w);
}
static void edit_pdf_link(W *w,Doc *d) {
    W *out=g_object_get_data(G_OBJECT(w),"out");
    W *target=g_object_get_data(G_OBJECT(w),"replace");
    const char *spec=g_object_get_data(G_OBJECT(w),"spec");
    if (!g_path_is_absolute(TXT(out))) {gtk_widget_grab_focus(out);return;}
    if (target && (!*TXT(target) || EQ(TXT(target),"remove"))) {gtk_widget_grab_focus(target);return;}
    job(d->s,NULL,"pdf-link-edit",TXT(out),(char *[]){d->pdf,(char*)spec,target?(char*)TXT(target):"remove",NULL},NULL);
    dismiss(w);
}
static void page_links_ready(Doc *d,const char *path) {
    J *data=json_object_from_file(path);
    g_unlink(path);
    if (!data) return;
    J *items=json_object_object_get(data,"links");
    const char *revision=json_object_get_string(json_object_object_get(data,"revision"));
    int page=json_object_get_int(json_object_object_get(data,"page"));
    S(heading)=F("Links on page %d",page);
    W *body=dialog(d->s,heading,540,430);
    W *out=entry("Edit copy • full output PDF path");
    W *replace=entry("Replacement HTTPS address or #page");
    APP(body,out); APP(body,replace);
    W *list=box(1,6);
    APP(body,grow(scroll(list)));
    if (!json_object_array_length(items)) APP(list,label("No link annotations on this page"));
    for (size_t i=0;i<json_object_array_length(items);i++) {
        J *obj=json_object_array_get_idx(items,i);
        const char *target=json_object_get_string(json_object_object_get(obj,"target"));
        S(spec)=F("%d:%d:%s",page,json_object_get_int(json_object_object_get(obj,"index")),revision);
        W *desc=gtk_label_new(target?:"Unsupported destination");
        gtk_label_set_wrap(GTK_LABEL(desc),TRUE);
        gtk_label_set_wrap_mode(GTK_LABEL(desc),PANGO_WRAP_WORD_CHAR);
        gtk_label_set_selectable(GTK_LABEL(desc),TRUE);
        APP(list,desc);
        W *actions=box(0,5); APP(list,actions);
        if (target) {
            W *open=btn(actions,NULL,target[0]=='#'?"Go to page":"Open in browser",follow_pdf_link,d);
            g_object_set_data_full(G_OBJECT(open),"target",g_strdup(target),g_free);
        }
        for (int remove=0;remove<2;remove++) {
            W *edit=btn(actions,NULL,remove?"Remove in copy":"Replace in copy",edit_pdf_link,d);
            g_object_set_data_full(G_OBJECT(edit),"spec",g_strdup(spec),g_free);
            g_object_set_data(G_OBJECT(edit),"out",out);
            if (!remove) g_object_set_data(G_OBJECT(edit),"replace",replace);
        }
    }
    json_object_put(data);
}
static void show_page_links(W *w,Doc *d) {
    if (!d->pdf) return;
    S(path)=scratch("json"); S(number)=F("%d",MAX(1,d->number));
    job(d->s,d,"pdf-links",path,(char *[]){d->pdf,number,NULL},page_links_ready);
}
