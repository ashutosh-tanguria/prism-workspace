static char*selected(Shell*s){GtkListBoxRow*r=gtk_list_box_get_selected_row(GTK_LIST_BOX(s->files));return r?g_object_get_data(G_OBJECT(r),"path"):NULL;}
static void activate_file(GtkListBox*b,GtkListBoxRow*r,Shell*s){open_path(s,g_object_get_data(G_OBJECT(r),"path"));}
static gboolean filter_row(GtkListBoxRow*r,void*x){Shell*s=x;S(p)=g_path_get_basename(g_object_get_data(G_OBJECT(r),"path"));return g_str_match_string(TXT(s->filter),p,TRUE);}
static void filter_change(W*w,Shell*s){gtk_list_box_invalidate_filter(GTK_LIST_BOX(s->files));}
static int compare_files(gconstpointer x,gconstpointer y){return g_ascii_strcasecmp(*(char**)x,*(char**)y);}
static void folder(Shell*s,const char*path){
 if(!path)return;
 S(p)=g_canonicalize_filename(path,NULL);g_autoptr(GDir)d=g_dir_open(p,0,NULL);
 if(!d){msg(s,"Directory unavailable");return;}
 if(!EQ(p,s->folder)){g_free(s->previous);s->previous=s->folder;s->folder=g_strdup(p);}
 gtk_editable_set_text(GTK_EDITABLE(s->address),p);
 gtk_list_box_remove_all(GTK_LIST_BOX(s->files));
 g_autoptr(GPtrArray)names=g_ptr_array_new_with_free_func(g_free);const char*n;
 while((n=g_dir_read_name(d))&&names->len<1500)if((*n!='.'||s->hidden)&&g_utf8_validate(n,-1,NULL))g_ptr_array_add(names,g_strdup(n));
 g_ptr_array_sort(names,compare_files);
 for(guint i=0;i<names->len;i++){
 char*name=names->pdata[i],*full=g_build_filename(p,name,NULL);
 W*r=gtk_list_box_row_new(),*b=pad(box(0,9),5);
 gboolean dir=g_file_test(full,G_FILE_TEST_IS_DIR);
 S(m)=g_content_type_guess(name,NULL,0,NULL);g_autoptr(GIcon)ic=g_content_type_get_symbolic_icon(m);
 W*img=dir?cl(gtk_image_new_from_icon_name("folder-symbolic"),"accent"):gtk_image_new_from_gicon(ic);
 APP(b,img);APP(b,wide(label(name)));if(dir)APP(b,gtk_image_new_from_icon_name("go-next-symbolic"));
 gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(r),b);
 g_object_set_data_full(G_OBJECT(r),"path",full,g_free);gtk_list_box_append(GTK_LIST_BOX(s->files),r);
 }
 S(t)=F("%u items%s",names->len,names->len==1500?" shown • list capped":"");msg(s,t);}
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
