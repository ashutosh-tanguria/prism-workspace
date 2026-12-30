static char*selected(Shell*s){
 GFileInfo*i=gtk_single_selection_get_selected_item(s->selection);
 if(!i)return NULL;
 if(!g_object_get_data(G_OBJECT(i),"path"))g_object_set_data_full(G_OBJECT(i),"path",g_build_filename(s->folder,g_file_info_get_name(i),NULL),g_free);
 return g_object_get_data(G_OBJECT(i),"path");}
static void activate_file(GtkListView*b,guint index,Shell*s){
 gtk_single_selection_set_selected(s->selection,index);S(p)=g_strdup(selected(s));open_path(s,p);}
static gboolean filter_row(void*item,void*x){Shell*s=x;GFileInfo*i=item;
 return (s->hidden||!g_file_info_get_is_hidden(i))&&(!*TXT(s->filter)||g_str_match_string(TXT(s->filter),g_file_info_get_display_name(i),TRUE));}
static void filter_change(W*w,Shell*s){gtk_filter_changed(s->filefilter,GTK_FILTER_CHANGE_DIFFERENT);}
static void row_setup(GtkSignalListItemFactory*f,GtkListItem*r,Shell*s){
 W*b=pad(box(0,9),5);APP(b,gtk_image_new());APP(b,wide(label("")));gtk_list_item_set_child(r,b);}
static void row_bind(GtkSignalListItemFactory*f,GtkListItem*r,Shell*s){
 GFileInfo*i=gtk_list_item_get_item(r);W*image=CHILD(gtk_list_item_get_child(r));GIcon*icon=g_file_info_get_symbolic_icon(i);
 if(icon)gtk_image_set_from_gicon(GTK_IMAGE(image),icon);else gtk_image_set_from_icon_name(GTK_IMAGE(image),"text-x-generic-symbolic");
 if(g_file_info_get_file_type(i)==G_FILE_TYPE_DIRECTORY)cl(image,"accent");else gtk_widget_remove_css_class(image,"accent");
 gtk_label_set_text(GTK_LABEL(NEXT(image)),g_file_info_get_display_name(i));}
static int compare_files(gconstpointer x,gconstpointer y,gpointer data){
 GFileInfo*a=(void*)x,*b=(void*)y;
 int dir=(g_file_info_get_file_type(b)==G_FILE_TYPE_DIRECTORY)-(g_file_info_get_file_type(a)==G_FILE_TYPE_DIRECTORY);
 return dir?dir:g_ascii_strcasecmp(g_file_info_get_display_name(a),g_file_info_get_display_name(b));}
static void load_error(GtkDirectoryList*l,GParamSpec*p,Shell*s){const GError*e=gtk_directory_list_get_error(l);if(e)msg(s,e->message);}
static void make_browser(Shell*s){
 s->dir=gtk_directory_list_new("standard::name,standard::display-name,standard::type,standard::is-hidden,standard::symbolic-icon",NULL);
 ON(s->dir,"notify::error",load_error,s);
 s->filefilter=GTK_FILTER(gtk_custom_filter_new(filter_row,s,NULL));
 GtkFilterListModel*filtered=gtk_filter_list_model_new(G_LIST_MODEL(s->dir),s->filefilter);
 GtkSortListModel*sorted=gtk_sort_list_model_new(G_LIST_MODEL(filtered),GTK_SORTER(gtk_custom_sorter_new(compare_files,NULL,NULL)));
 gtk_sort_list_model_set_incremental(sorted,TRUE);s->selection=gtk_single_selection_new(G_LIST_MODEL(sorted));gtk_single_selection_set_autoselect(s->selection,FALSE);
 GtkListItemFactory*f=gtk_signal_list_item_factory_new();ON(f,"setup",row_setup,s);ON(f,"bind",row_bind,s);
 s->files=gtk_list_view_new(GTK_SELECTION_MODEL(s->selection),f);ON(s->files,"activate",activate_file,s);}
static void folder(Shell*s,const char*path){
 if(!path)return;S(p)=g_canonicalize_filename(path,NULL);
 if(!EQ(p,s->folder)){g_free(s->previous);s->previous=s->folder;s->folder=g_strdup(p);}
 gtk_editable_set_text(GTK_EDITABLE(s->address),p);gtk_editable_set_position(GTK_EDITABLE(s->address),-1);
 g_autoptr(GFile)f=g_file_new_for_path(p);gtk_directory_list_set_file(s->dir,f);filter_change(NULL,s);}
static void address(W*w,Shell*s){folder(s,TXT(w));}
static void recent(Shell*s){
 clear(s->recent);if(!pref("history",1))return;
 sqlite3_stmt*q=NULL;sqlite3_prepare_v2(db,"SELECT v FROM state WHERE k LIKE 'recent:%' ORDER BY rowid DESC LIMIT 4",-1,&q,NULL);
 while(sqlite3_step(q)==SQLITE_ROW){const char*v=(const char*)sqlite3_column_text(q,0);S(n)=g_path_get_basename(v);S(a)=F("Open:%s",v);W*w=cmd(s->recent,s,NULL,n,a);gtk_label_set_xalign(GTK_LABEL(CHILD(w)),0);gtk_label_set_ellipsize(GTK_LABEL(CHILD(w)),PANGO_ELLIPSIZE_MIDDLE);}
 sqlite3_finalize(q);}
static void inspect(Shell*s){
 if(!s->info)return;
 clear(s->info);Doc*d=current(s);APP(s->info,cl(label("Inspector"),"section"));if(!d)return;
 S(n)=g_path_get_basename(d->path);APP(s->info,label(n));APP(s->info,cl(label(d->kind),"accent"));
 GStatBuf st;if(g_stat(d->path,&st))return;
 S(size)=g_format_size(st.st_size);S(mode)=F("Permissions   %03o",st.st_mode&0777);S(m)=g_content_type_guess(d->path,NULL,0,NULL);
 g_autoptr(GDateTime)date=g_date_time_new_from_unix_local(st.st_mtime);S(t)=g_date_time_format(date,"%d %b %Y  •  %H:%M");
 APP(s->info,label(m));APP(s->info,label(size));APP(s->info,label(t));APP(s->info,label(mode));
 cmd(s->info,s,NULL,"Copy path","Copy path");cmd(s->info,s,NULL,"Reveal in Files","Reveal");cmd(s->info,s,NULL,"Add to shelf","Collect");cmd(s->info,s,NULL,"Open externally","External");}
static void prompt_ok(W*w,Shell*s){
 W*b=gtk_widget_get_parent(w);const char*a=g_object_get_data(G_OBJECT(b),"action");const char*v=TXT(CHILD(b));if(!*v)return;
 if(EQ(a,"Rename")||EQ(a,"New folder")){
 if(strchr(v,'/')||EQ(v,".")||EQ(v,".."))return;
 S(p)=g_build_filename(s->folder,v,NULL);GError*e=NULL;
 g_autoptr(GFile)dst=g_file_new_for_path(p);
 if(EQ(a,"Rename")&&selected(s)){g_autoptr(GFile)src=g_file_new_for_path(selected(s));g_file_move(src,dst,G_FILE_COPY_NOFOLLOW_SYMLINKS,NULL,NULL,NULL,&e);}
 else g_file_make_directory(dst,NULL,&e);
 folder(s,s->folder);if(e){msg(s,e->message);g_error_free(e);}}
 else if(EQ(a,"Save workspace")){S(k)=F("workspace:%s",v);S(act)=F("Store:%s",k);action(s,act);}
 else if(EQ(a,"Open workspace")){S(act)=F("Workspace:%s",v);action(s,act);}
 else {S(p)=F("%s:%s",EQ(a,"New space")?"Space":"Note",v);open_path(s,p);}
 dismiss(b);}
static void prompt(Shell*s,const char*a){W*b=dialog(s,a,370,120);g_object_set_data_full(G_OBJECT(b),"action",g_strdup(a),g_free);W*e=entry("Name");APP(b,e);
 if(EQ(a,"Rename")&&selected(s)){S(n)=g_path_get_basename(selected(s));gtk_editable_set_text(GTK_EDITABLE(e),n);}
 cl(btn(b,NULL,a,prompt_ok,s),"suggested-action");ON(e,"activate",prompt_ok,s);}
static void paste(Shell*s){
 if(!s->clipboard)return;
 S(n)=g_path_get_basename(s->clipboard);S(p)=g_build_filename(s->folder,n,NULL);
 g_autoptr(GFile)a=g_file_new_for_path(s->clipboard),b=g_file_new_for_path(p);GError*e=NULL;
 if(s->cut)g_file_move(a,b,G_FILE_COPY_NOFOLLOW_SYMLINKS,NULL,NULL,NULL,&e);
 else g_file_copy(a,b,G_FILE_COPY_NOFOLLOW_SYMLINKS,NULL,NULL,NULL,&e);
 if(e){msg(s,e->message);g_error_free(e);}else folder(s,s->folder);}
static void choose_done(GtkNativeDialog*n,int response,Shell*s){
 if(response==GTK_RESPONSE_ACCEPT){g_autoptr(GListModel)list=gtk_file_chooser_get_files(GTK_FILE_CHOOSER(n));
 for(guint i=0;i<g_list_model_get_n_items(list);i++){g_autoptr(GFile)file=g_list_model_get_item(list,i);S(p)=g_file_get_path(file);open_path(s,p);}}
 g_object_unref(n);}
static void choose(Shell*s){GtkFileChooserNative*n=gtk_file_chooser_native_new("Open files",GTK_WINDOW(s->win),GTK_FILE_CHOOSER_ACTION_OPEN,"Open","Cancel");gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(n),TRUE);ON(n,"response",choose_done,s);gtk_native_dialog_show(GTK_NATIVE_DIALOG(n));}
