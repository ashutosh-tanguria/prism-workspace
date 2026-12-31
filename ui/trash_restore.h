// The desktop trash backend owns the original path and deletion metadata.
static void trash_result(GObject *source,GAsyncResult *result,gpointer data) {
    W *row=data;
    g_autoptr(GError) error=NULL;
    gboolean ok=g_file_move_finish(G_FILE(source),result,&error);
    gtk_button_set_label(GTK_BUTTON(row),ok?"Restored":error->message);
    gtk_widget_set_sensitive(row,!ok);
    g_object_unref(row);
    g_application_release(G_APPLICATION(app));
}
static void restore_item(W *row,GFile *source) {
    const char *path=g_object_get_data(G_OBJECT(row),"original");
    g_autoptr(GFile) target=g_file_new_for_path(path);
    gtk_widget_set_sensitive(row,FALSE);
    g_application_hold(G_APPLICATION(app));
    g_file_move_async(source,target,G_FILE_COPY_NOFOLLOW_SYMLINKS,G_PRIORITY_DEFAULT,NULL,
                      NULL,NULL,trash_result,g_object_ref(row));
}
static void trash_rows(W *more,GFileEnumerator *items) {
    W *list=gtk_widget_get_parent(more);
    for (int i=0;i<100;i++) {
        g_autoptr(GError) error=NULL;
        g_autoptr(GFileInfo) info=g_file_enumerator_next_file(items,NULL,&error);
        if (!info) {
            if (error) APP(list,gtk_label_new(error->message));
            else if (CHILD(list)==more) APP(list,gtk_label_new("No items to restore"));
            gtk_widget_hide(more);
            break;
        }
        const char *origin=g_file_info_get_attribute_byte_string(info,G_FILE_ATTRIBUTE_TRASH_ORIG_PATH);
        if (!origin || !g_path_is_absolute(origin)) continue;
        const char *time=g_file_info_get_attribute_string(info,G_FILE_ATTRIBUTE_TRASH_DELETION_DATE);
        S(path)=g_filename_display_name(origin);
        S(caption)=F("Restore   %s   %s",time?:"",path);
        GFile *file=g_file_enumerator_get_child(items,info);
        W *row=btn(list,NULL,caption,restore_item,file);
        g_object_set_data_full(G_OBJECT(row),"trash-file",file,g_object_unref);
        g_object_set_data_full(G_OBJECT(row),"original",g_strdup(origin),g_free);
    }
}
static void restore_trash(W *trigger,Shell *s) {
    g_autoptr(GFile) root=g_file_new_for_uri("trash:///");
    g_autoptr(GError) error=NULL;
    GFileEnumerator *items=g_file_enumerate_children(root,"standard::name,trash::orig-path,trash::deletion-date",
        G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS,NULL,&error);
    if (!items) { msg(s,error->message); return; }
    W *body=dialog(s,"Restore from system Trash",620,460);
    APP(body,gtk_label_new("Restore to the original folder. Existing names are kept."));
    W *list=box(1,4);
    APP(body,grow(scroll(list)));
    W *more=btn(list,NULL,"Load more",trash_rows,items);
    g_object_set_data_full(G_OBJECT(more),"items",items,g_object_unref);
    trash_rows(more,items);
}
