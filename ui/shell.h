static Shell*window(void);
static void connect_panel(Shell*);
static void palette_run(W*w,Shell*s){S(a)=g_strdup(g_object_get_data(G_OBJECT(w),"act"));dismiss(w);action(s,a);}
static void palette_filter(W*w,W*b){
 S(query)=g_utf8_casefold(TXT(w),-1);
 for(W*r=CHILD(b);r;r=NEXT(r)){
 S(name)=g_utf8_casefold(gtk_button_get_label(GTK_BUTTON(r)),-1);const char*q=query;
 for(char*p=name;*q&&*p;p++)if(*p==*q)q++;gtk_widget_set_visible(r,!*q);}}
static void palette_enter(W*w,W*b){for(W*r=CHILD(b);r;r=NEXT(r))if(gtk_widget_get_visible(r)){gtk_widget_activate(r);break;}}
static void palette_item(W*b,Shell*s,const char*display,const char*a){
 W*w=btn(b,NULL,display,palette_run,s);gtk_label_set_xalign(GTK_LABEL(CHILD(w)),0);gtk_label_set_ellipsize(GTK_LABEL(CHILD(w)),PANGO_ELLIPSIZE_MIDDLE);g_object_set_data_full(G_OBJECT(w),"act",g_strdup(a),g_free);}
static void palette(Shell*s){
 W*b=dialog(s,"Commands",535,460),*e=entry("Search commands, tabs and spaces…"),*list=box(1,3);APP(b,e);APP(b,scroll(list));
 const char*items[]={"Open files     Ctrl+O","New space","New note","Convert     Ctrl+Shift+E","Collect     Ctrl+J","Shelf","Connect","Settings     Ctrl+,","Zen     F9","Fullscreen     F11","Sidebar     F6","File browser     F7","Inspector     F8","Tab bar     F4","Toolbar     F3","Status bar     F2","Save     Ctrl+S","Find     Ctrl+F","New window     Ctrl+N","Duplicate tab","Pin / unpin","Close     Ctrl+W","Reopen","Save workspace","Open workspace","Copy path","Reveal","External","New folder","Rename","Copy","Cut","Paste","Hidden files","Trash selected","Cancel jobs","Discard changes",NULL};
 for(int i=0;items[i];i++){S(a)=g_strdup(items[i]);char*space=strstr(a,"     ");if(space)*space=0;palette_item(list,s,items[i],a);}
 for(int i=0;i<gtk_notebook_get_n_pages(GTK_NOTEBOOK(s->tabs));i++){Doc*d=g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(s->tabs),i)),"doc");S(a)=F("Tab:%d",i);S(name)=F("Switch   %s",d->path);palette_item(list,s,name,a);}
 for(int i=0;themes[i];i++){S(a)=F("Theme:%d",i);palette_item(list,s,themes[i],a);}
 sqlite3_stmt*q=NULL;sqlite3_prepare_v2(db,"SELECT k FROM state WHERE k LIKE 'Space:%' OR k LIKE 'Note:%' OR k LIKE 'workspace:%' OR k LIKE 'recent:%' ORDER BY rowid DESC LIMIT 150",-1,&q,NULL);
 while(sqlite3_step(q)==SQLITE_ROW){const char*k=(const char*)sqlite3_column_text(q,0);S(a)=g_str_has_prefix(k,"workspace:")?F("Workspace:%s",k+10):F("Open:%s",g_str_has_prefix(k,"recent:")?k+7:k);palette_item(list,s,k,a);}sqlite3_finalize(q);
 ON(e,"changed",palette_filter,list);ON(e,"activate",palette_enter,list);gtk_widget_grab_focus(e);}
static void panels(Shell*s){
 int mask=s->zen?127:s->panels;
 gtk_widget_set_visible(s->side,!(mask&1));gtk_widget_set_visible(s->info,!(mask&2));gtk_widget_set_visible(s->status,!(mask&4));
 gtk_widget_set_visible(s->head,!(mask&8));gtk_notebook_set_show_tabs(GTK_NOTEBOOK(s->tabs),!(mask&16));gtk_widget_set_visible(s->tools,!(mask&32));
 for(int i=0;i<gtk_notebook_get_n_pages(GTK_NOTEBOOK(s->tabs));i++){Doc*d=g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(s->tabs),i)),"doc");gtk_widget_set_visible(d->bar,!(mask&8));}
 num("panels",s->panels);}
static void store_tabs(Shell*s,const char*k,gboolean shelf){
 S(old)=get(k,"[]");J*a=shelf?json_tokener_parse(old):json_object_new_array();
 for(int i=0;i<gtk_notebook_get_n_pages(GTK_NOTEBOOK(s->tabs));i++){
 Doc*d=g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(s->tabs),i)),"doc");if(!shelf||current(s)==d)push(a,js(d->path));}
 put(k,encode(a));json_object_put(a);msg(s,shelf?"Collected • Ctrl+K → Shelf":"Workspace saved");}
static void load_tabs(Shell*s,const char*k,gboolean place){
 S(data)=get(k,"[]");J*a=json_tokener_parse(data);if(!a)return;
 if(!len(a))msg(s,"No saved items");
 for(size_t i=0;i<len(a);i++){const char*p=json_object_get_string(at(a,i));if(place)add_card(current(s),p,40+i%3*230,40+i/3*130);else open_path(s,p);}json_object_put(a);}
static void discard(W*w,Doc*d){dismiss(w);d->dirty=FALSE;d->pin=FALSE;close_doc(NULL,d);}
static void action(Shell*s,const char*a){
 Doc*d=current(s);const char*file=selected(s);
 if(EQ(a,"Commands"))palette(s);
 else if(EQ(a,"Connect"))connect_panel(s);
 else if(EQ(a,"Open files"))choose(s);
 else if(EQ(a,"Settings"))settings(s);
 else if(EQ(a,"New window"))window();
 else if(EQ(a,"Convert"))convert(s);
 else if(EQ(a,"New space")||EQ(a,"New note")||EQ(a,"Save workspace")||EQ(a,"Open workspace")||EQ(a,"Rename")||EQ(a,"New folder"))prompt(s,a);
 else if(g_str_has_prefix(a,"Tab:"))gtk_notebook_set_current_page(GTK_NOTEBOOK(s->tabs),atoi(a+4));
 else if(g_str_has_prefix(a,"Theme:")){num("theme",atoi(a+6));style();}
 else if(g_str_has_prefix(a,"Store:"))store_tabs(s,a+6,FALSE);
 else if(g_str_has_prefix(a,"Workspace:")){S(k)=F("workspace:%s",a+10);load_tabs(s,k,FALSE);}
 else if(g_str_has_prefix(a,"Open:"))open_path(s,a+5);
 else if(EQ(a,"Collect")&&d)store_tabs(s,"shelf",TRUE);
 else if(EQ(a,"Shelf"))load_tabs(s,"shelf",FALSE);
 else if(EQ(a,"Place shelf")&&d&&d->board)load_tabs(s,"shelf",TRUE);
 else if(EQ(a,"Cancel jobs")){cancel(s,NULL);msg(s,"Cancelled");}
 else if(EQ(a,"Fullscreen")){if(gtk_window_is_fullscreen(GTK_WINDOW(s->win)))gtk_window_unfullscreen(GTK_WINDOW(s->win));else gtk_window_fullscreen(GTK_WINDOW(s->win));}
 else if(EQ(a,"Zen")||EQ(a,"Escape")){s->zen=!s->zen&&!EQ(a,"Escape");panels(s);}
 else if(EQ(a,"Up")){S(p)=g_path_get_dirname(s->folder);folder(s,p);}
 else if(EQ(a,"Back"))folder(s,s->previous);
 else if(EQ(a,"Home"))folder(s,g_get_home_dir());
 else if(EQ(a,"Hidden files")){s->hidden=!s->hidden;folder(s,s->folder);}
 else if(EQ(a,"Reopen")){S(p)=get("closed",NULL);open_path(s,p);}
 else if((EQ(a,"Copy")||EQ(a,"Cut"))&&file){g_free(s->clipboard);s->clipboard=g_strdup(file);s->cut=EQ(a,"Cut");msg(s,"Ready to paste");}
 else if(EQ(a,"Paste"))paste(s);
 else if(EQ(a,"Trash selected")&&file){g_autoptr(GFile)f=g_file_new_for_path(file);if(g_file_trash(f,NULL,NULL))folder(s,s->folder);else msg(s,"Trash unavailable");}
 else if(d&&EQ(a,"Save"))save(d);
 else if(d&&EQ(a,"Discard changes")&&d->dirty){W*b=dialog(s,"Discard unsaved edits?",350,100);cl(btn(b,NULL,"Discard and close",discard,d),"destructive-action");}
 else if(d&&EQ(a,"Close"))close_doc(NULL,d);
 else if(d&&EQ(a,"Find")&&d->extra)search_toggle(NULL,d);
 else if(d&&EQ(a,"Duplicate tab")){S(p)=g_strdup(d->path);open_path(s,p);}
 else if(d&&EQ(a,"Pin / unpin")){d->pin=!d->pin;msg(s,d->pin?"Tab pinned":"Tab unpinned");}
 else if(d&&EQ(a,"Copy path"))gdk_clipboard_set_text(gtk_widget_get_clipboard(s->win),d->path);
 else if(d&&(EQ(a,"Reveal")||EQ(a,"External"))){
 S(p)=EQ(a,"Reveal")?g_path_get_dirname(d->path):g_strdup(d->path);
 if(!g_path_is_absolute(p))return;
 g_autoptr(GFile)f=g_file_new_for_path(p);g_autoptr(GtkFileLauncher)l=gtk_file_launcher_new(f);gtk_file_launcher_set_always_ask(l,EQ(a,"External"));gtk_file_launcher_launch(l,GTK_WINDOW(s->win),NULL,NULL,NULL);}
 else {const char*keys[]={"Sidebar","Inspector","Status bar","Toolbar","Tab bar","File browser",NULL};for(int i=0;keys[i];i++)if(EQ(a,keys[i])){s->panels^=1<<i;panels(s);return;}msg(s,"Select a compatible item first");}}
static gboolean keys(GtkEventControllerKey*c,guint k,guint code,GdkModifierType m,Shell*s){
 const char*a=NULL;
 if(s->quick&&(k==GDK_KEY_Escape||k==GDK_KEY_Right||k==GDK_KEY_Left)){
 Doc*d=s->quick;
 if(d->dirty){s->quick=NULL;s->zen=FALSE;panels(s);return TRUE;}
 int next=(int)gtk_single_selection_get_selected(s->selection)+(k==GDK_KEY_Right?1:-1);
 close_doc(NULL,d);s->quick=NULL;
 if(k!=GDK_KEY_Escape&&next>=0&&next<(int)g_list_model_get_n_items(G_LIST_MODEL(s->selection))){
 gtk_single_selection_set_selected(s->selection,next);Doc*before=current(s);open_path(s,selected(s));if(before!=current(s))s->quick=current(s);}
 s->zen=s->quick!=NULL;panels(s);if(!s->zen)gtk_widget_grab_focus(s->files);return TRUE;}

 if(m&GDK_CONTROL_MASK){switch(gdk_keyval_to_lower(k)){
 case GDK_KEY_k:a="Commands";break;case GDK_KEY_j:a="Collect";break;case GDK_KEY_s:a="Save";break;case GDK_KEY_o:a="Open files";break;case GDK_KEY_w:a="Close";break;case GDK_KEY_n:a="New window";break;case GDK_KEY_f:a="Find";break;case GDK_KEY_comma:a="Settings";break;case GDK_KEY_e:if(m&GDK_SHIFT_MASK)a="Convert";break;case GDK_KEY_Escape:a="Cancel jobs";break;}}
 else switch(k){
 case GDK_KEY_F2:a="Status bar";break;case GDK_KEY_F3:a="Toolbar";break;case GDK_KEY_F4:a="Tab bar";break;case GDK_KEY_F6:a="Sidebar";break;case GDK_KEY_F7:a="File browser";break;case GDK_KEY_F8:a="Inspector";break;case GDK_KEY_F9:a="Zen";break;case GDK_KEY_F11:a="Fullscreen";break;case GDK_KEY_Escape:a="Escape";break;
 case GDK_KEY_space:{W*focus=gtk_window_get_focus(GTK_WINDOW(s->win));if(focus&&gtk_widget_is_ancestor(focus,s->files)&&selected(s)){
 Doc*before=current(s);open_path(s,selected(s));if(before!=current(s)){s->quick=current(s);s->zen=TRUE;panels(s);}return TRUE;}break;}}
 if(a){action(s,a);return TRUE;}return FALSE;}
static gboolean closing(W*w,Shell*s){
 GtkNotebook*n=GTK_NOTEBOOK(s->tabs);for(int i=0;i<gtk_notebook_get_n_pages(n);i++){Doc*d=g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(n,i)),"doc");if(d->dirty){gtk_notebook_set_current_page(n,i);msg(s,"Unsaved changes • Ctrl+S to save or Ctrl+K → Discard changes");return TRUE;}}
 if(pref("history",1))store_tabs(s,"session",FALSE);cancel(s,NULL);return FALSE;}
static void switched(GtkNotebook*n,W*w,guint index,Shell*s){Doc*d=current(s);if(d&&d->media)gtk_media_stream_pause(gtk_video_get_media_stream(GTK_VIDEO(d->media)));}
static void switched_after(GtkNotebook*n,W*w,guint index,Shell*s){inspect(s);panels(s);}
static Shell*window(void){
 Shell*s=g_new0(Shell,1);W*w=s->win=cl(gtk_application_window_new(app),"prism");gtk_window_set_title(GTK_WINDOW(w),"PRISM");gtk_window_set_default_size(GTK_WINDOW(w),1120,745);
 W*h=s->head=gtk_header_bar_new();gtk_window_set_titlebar(GTK_WINDOW(w),h);
 #define left(w) gtk_header_bar_pack_start(GTK_HEADER_BAR(h),w)
 #define right(w) gtk_header_bar_pack_end(GTK_HEADER_BAR(h),w)
 g_autoptr(GBytes)svg=g_bytes_new_static(prism_svg,prism_svg_len);g_autoptr(GdkTexture)logo=gdk_texture_new_from_bytes(svg,NULL);W*mark=logo?gtk_image_new_from_paintable(GDK_PAINTABLE(logo)):gtk_image_new_from_icon_name("application-x-executable-symbolic");gtk_image_set_pixel_size(GTK_IMAGE(mark),30);left(mark);left(cl(gtk_label_new("PRISM"),"brand"));left(cmd(NULL,s,"sidebar-show-symbolic","Sidebar   F6","Sidebar"));left(cmd(NULL,s,"document-open-symbolic","Open   Ctrl+O","Open files"));
 gtk_header_bar_set_title_widget(GTK_HEADER_BAR(h),cmd(NULL,s,NULL,"Search & commands      Ctrl K","Commands"));
 right(cmd(NULL,s,"emblem-system-symbolic","Settings","Settings"));right(cmd(NULL,s,"dialog-information-symbolic","Inspector   F8","Inspector"));right(cmd(NULL,s,"network-transmit-receive-symbolic","Connect","Connect"));right(cmd(NULL,s,"document-send-symbolic","Conversion Studio","Convert"));
 W*b=box(1,0),*r=box(0,0);gtk_window_set_child(GTK_WINDOW(w),b);APP(b,grow(r));
 W*side=s->side=cl(box(1,4),"side");gtk_widget_set_hexpand(side,FALSE);gtk_widget_set_size_request(side,pref("width",240),-1);APP(r,side);
 APP(side,cl(label("WORKSPACE"),"section"));W*actions=box(0,4);APP(side,actions);cmd(actions,s,NULL,"+ Space","New space");cmd(actions,s,NULL,"+ Note","New note");cmd(actions,s,"folder-download-symbolic","Shelf","Shelf");
 APP(side,cl(label("RECENT"),"section"));s->recent=box(1,0);APP(side,s->recent);
 W*t=s->tools=box(1,6);APP(side,grow(t));W*row=box(0,1);APP(t,row);APP(row,wide(cl(label("FILES"),"section")));cmd(row,s,"go-previous-symbolic","Back","Back");cmd(row,s,"go-up-symbolic","Parent","Up");cmd(row,s,"user-home-symbolic","Home","Home");
 s->address=entry("Location");APP(t,s->address);ON(s->address,"activate",address,s);
 s->filter=gtk_search_entry_new();APP(t,s->filter);ON(s->filter,"search-changed",filter_change,s);
 make_browser(s);
 APP(t,scroll(s->files));
 s->tabs=gtk_notebook_new();gtk_notebook_set_scrollable(GTK_NOTEBOOK(s->tabs),TRUE);APP(r,wide(s->tabs));
 s->info=pad(box(1,10),14);gtk_widget_set_hexpand(s->info,FALSE);gtk_widget_set_size_request(s->info,175,-1);APP(r,s->info);
 s->status=cl(label("Ready"),"status");APP(b,s->status);
 s->panels=pref("panels",2);panels(s);recent(s);folder(s,g_get_home_dir());
 ON(s->tabs,"switch-page",switched,s);g_signal_connect_after(s->tabs,"switch-page",G_CALLBACK(switched_after),s);
 GtkEventController*c=gtk_event_controller_key_new();gtk_event_controller_set_propagation_phase(c,GTK_PHASE_CAPTURE);ON(c,"key-pressed",keys,s);gtk_widget_add_controller(w,c);
 GtkDropTarget*drop=gtk_drop_target_new(GDK_TYPE_FILE_LIST,GDK_ACTION_COPY);ON(drop,"drop",drop_files,s);gtk_widget_add_controller(s->tabs,GTK_EVENT_CONTROLLER(drop));
 ON(w,"close-request",closing,s);g_object_set_data(G_OBJECT(w),"shell",s);gtk_window_present(GTK_WINDOW(w));return s;}
static int launch(GApplication*a,GApplicationCommandLine*cmdline,gpointer data){
 if(!css){css=gtk_css_provider_new();gtk_style_context_add_provider_for_display(gdk_display_get_default(),GTK_STYLE_PROVIDER(css),GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);style();}
 int argc;g_auto(GStrv)v=g_application_command_line_get_arguments(cmdline,&argc);GtkWindow*active=gtk_application_get_active_window(app);Shell*s=active?g_object_get_data(G_OBJECT(active),"shell"):NULL;
 if(!s||argc==1||EQ(v[1],"--new-window"))s=window();
 for(int i=1;i<argc;i++){
 if(EQ(v[i],"--new-window"))continue;
 if(EQ(v[i],"--workspace")&&i+1<argc){S(k)=F("workspace:%s",v[++i]);load_tabs(s,k,FALSE);continue;}
 g_autoptr(GFile)f=g_application_command_line_create_file_for_arg(cmdline,v[i]);S(p)=g_file_get_path(f);open_path(s,p);}
 if(argc==1&&pref("restore",0)&&pref("history",1))load_tabs(s,"session",FALSE);
 if(!current(s))board_open(s,"Space:Studio");
 gtk_window_present(GTK_WINDOW(s->win));return 0;}
int desktop(int argc,char**argv){
 umask(0077);exe=g_file_read_link("/proc/self/exe",NULL);temp=g_dir_make_tmp("prism-XXXXXX",NULL);
 S(dir)=g_build_filename(g_get_user_data_dir(),"prism",NULL);S(path)=g_build_filename(dir,"workspace.sqlite",NULL);
 if(!temp||g_mkdir_with_parents(dir,0700)||sqlite3_open(path,&db)!=SQLITE_OK)return 1;
 sqlite3_busy_timeout(db,1200);
 if(sqlite3_exec(db,"CREATE TABLE IF NOT EXISTS state(k TEXT PRIMARY KEY,v TEXT,t INTEGER);PRAGMA user_version=1",NULL,NULL,NULL))return 1;
 app=gtk_application_new("io.prism.Workspace",G_APPLICATION_HANDLES_COMMAND_LINE);ON(app,"command-line",launch,NULL);int code=g_application_run(G_APPLICATION(app),argc,argv);
 g_object_unref(app);sqlite3_close(db);GDir*d=g_dir_open(temp,0,NULL);if(d){const char*n;while((n=g_dir_read_name(d))){S(p)=g_build_filename(temp,n,NULL);g_unlink(p);}g_dir_close(d);}g_rmdir(temp);return code;}
