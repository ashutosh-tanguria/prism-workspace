static const char*themes[]={"Crystal Glass","Midnight","Graphite","Arctic","Aurora","Obsidian","System Adaptive",NULL};
static void style(void){
 int i=CLAMP(pref("theme",0),0,6);
 gboolean dark=i==1||i==2||i==5;
 if(i==6){const char*th=g_getenv("GTK_THEME");dark=th&&strstr(th,"dark");GSettingsSchemaSource*source=g_settings_schema_source_get_default();g_autoptr(GSettingsSchema)schema=source?g_settings_schema_source_lookup(source,"org.gnome.desktop.interface",TRUE):NULL;if(schema&&g_settings_schema_has_key(schema,"color-scheme")){g_autoptr(GSettings)s=g_settings_new_full(schema,NULL,NULL);S(v)=g_settings_get_string(s,"color-scheme");dark=EQ(v,"prefer-dark");}}
 g_object_set(gtk_settings_get_default(),"gtk-application-prefer-dark-theme",dark,"gtk-enable-animations",pref("motion",1)!=0,NULL);
 const char*base=dark?(i==5?"#101115":"#1e2230"):(i==3?"#ffffff":"#f7f9fd");
 const char*surface=dark?"#2d3241":"#ffffff",*ink=dark?"#eef2ff":"#202a42",*tint=dark?(i==2?"#292929":"#202535"):(i==4?"#d8edf2":"#e6ecf8");
 const char*accent=pref("accent",0)?(dark?"#5fe0bf":"#007a6c"):(dark?"#94abff":"#465dd3");
 S(code)=F("window.prism { background-color:alpha(%s,%d.%02d);color:%s;font-size:%dpt; }"
 ".prism .side {background:alpha(%s,%d.%02d);border-right:1px solid alpha(%s,.10);padding:10px;}"
 ".prism headerbar {background:alpha(%s,.93);color:%s;border-bottom:1px solid alpha(%s,.09);box-shadow:none;padding:5px 10px;}"
 ".prism .brand {font-weight:900;letter-spacing:2px;font-size:11pt;color:%s;}"
 ".prism .section {font-size:9pt;font-weight:700;letter-spacing:.5px;color:alpha(%s,.68);margin:6px 4px;}"
 ".prism notebook {border:none;background:transparent;} .prism notebook>header{background:transparent;border:none;box-shadow:none;padding:6px;}"
 ".prism tab {min-height:28px;padding:2px 10px;border-radius:11px;box-shadow:none;color:alpha(%s,.65);}"
 ".prism tab:checked {background:%s;color:%s;box-shadow:0 1px 4px alpha(black,.12);}"
 ".prism tab button {padding:1px;min-height:18px;min-width:18px;}"
 ".prism stack {background:%s;} .prism .paper {background:%s;} .prism .bar {background:%s;padding:6px 12px;border-bottom:1px solid alpha(%s,.08);}"
 ".prism .side listview,.prism .side list,.prism .side viewport {background:transparent;color:%s;} .prism row {border-radius:9px;padding:3px;}"
 ".prism row:selected,.prism button.flat:hover {background:alpha(%s,.15);color:%s;}"
 ".prism button.flat {border-radius:9px;min-height:%dpx;padding:3px 7px;color:%s;}"
 ".prism .accent,.prism .dirty {color:%s;font-weight:700;} .prism entry {border-radius:9px;}"
 ".prism .status {padding:6px 16px;font-size:9pt;color:alpha(%s,.75);}"
 ".prism .logo {background:linear-gradient(135deg,#6474ec,#397bd0);color:white;border-radius:10px;padding:4px 9px;font-weight:bold;}",
 base,pref("opacity",98)/100,pref("opacity",98)%100,ink,pref("font",10),tint,pref("side-alpha",84)/100,pref("side-alpha",84)%100,ink,base,ink,ink,ink,ink,ink,surface,ink,base,dark?"#161b24":"#e9edf4",surface,ink,ink,accent,ink,pref("compact",0)?19:26,ink,accent,ink);
 gtk_css_provider_load_from_string(css,code);}
static void tune(W*w,GParamSpec*p,Shell*s){
 char*k=g_object_get_data(G_OBJECT(w),"key");int value=GTK_IS_SWITCH(w)?gtk_switch_get_active(GTK_SWITCH(w)):GTK_IS_DROP_DOWN(w)?gtk_drop_down_get_selected(GTK_DROP_DOWN(w)):gtk_range_get_value(GTK_RANGE(w));num(k,value);style();if(EQ(k,"width"))gtk_widget_set_size_request(s->side,value,-1);}
static void setting(W*b,Shell*s,const char*name,const char*k,int def,int min,int max){
 W*r=box(0,10);APP(b,r);APP(r,wide(label(name)));W*w;
 if(EQ(k,"theme")){w=gtk_drop_down_new_from_strings(themes);gtk_drop_down_set_selected(GTK_DROP_DOWN(w),pref(k,def));ON(w,"notify::selected",tune,s);}
 else if(max){w=gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL,min,max,1);gtk_widget_set_size_request(w,180,-1);gtk_range_set_value(GTK_RANGE(w),pref(k,def));}
 else{w=gtk_switch_new();gtk_switch_set_active(GTK_SWITCH(w),pref(k,def));ON(w,"notify::active",tune,s);}
 APP(r,w);g_object_set_data(G_OBJECT(w),"key",(void*)k);}
static void scale_change(W*w,Shell*s){tune(w,NULL,s);}
static void reset_style(W*w,Shell*s){sqlite3_exec(db,"DELETE FROM state WHERE k IN ('theme','opacity','side-alpha','font','width','accent','compact','motion','board-dark')",NULL,NULL,NULL);style();gtk_widget_set_size_request(s->side,240,-1);dismiss(w);}
static void privacy_clear(W*w,Shell*s){sqlite3_exec(db,"DELETE FROM state WHERE k LIKE 'recent:%' OR k IN ('session','closed','shelf')",NULL,NULL,NULL);recent(s);msg(s,"Recent files, shelf and session cleared");}
static void settings(Shell*s){
 W*b=dialog(s,"Settings",470,570),*n=gtk_notebook_new();APP(b,grow(n));W*a=pad(box(1,12),12);gtk_notebook_append_page(GTK_NOTEBOOK(n),a,label("Appearance Studio"));
 setting(a,s,"Material","theme",0,0,0);setting(a,s,"Window opacity","opacity",98,65,100);setting(a,s,"Sidebar tint","side-alpha",84,0,100);setting(a,s,"Sidebar width","width",240,200,390);setting(a,s,"Type size","font",10,9,17);
 setting(a,s,"Teal accent","accent",0,0,0);setting(a,s,"Compact controls","compact",0,0,0);setting(a,s,"Animations","motion",1,0,0);setting(a,s,"Midnight board","board-dark",0,0,0);
 for(W*r=CHILD(a);r;r=NEXT(r)){W*w=gtk_widget_get_last_child(r);if(GTK_IS_SCALE(w))ON(w,"value-changed",scale_change,s);}
 btn(a,NULL,"Reset appearance",reset_style,s);
 W*e=pad(box(1,8),12);gtk_notebook_append_page(GTK_NOTEBOOK(n),e,label("File Engines"));
 S(ver)=F("GTK %d.%d.%d   •   SQLite %s",gtk_get_major_version(),gtk_get_minor_version(),gtk_get_micro_version(),sqlite3_libversion());APP(e,label(ver));
 const char*eng[]={"qpdf","pdftocairo","pdftotext","libreoffice","bwrap","ffmpeg","tesseract",NULL};
 for(int i=0;eng[i];i++){S(p)=g_find_program_in_path(eng[i]);S(t)=F("%s    %s",eng[i],p?"•  Installed":"•  Missing");APP(e,label(t));}
 APP(e,label("Transparency depends on compositor • no blur"));
 W*p=pad(box(1,12),12);gtk_notebook_append_page(GTK_NOTEBOOK(n),p,label("Privacy"));
 setting(p,s,"Record recent files and session","history",1,0,0);setting(p,s,"Reopen session on launch","restore",0,0,0);
 btn(p,NULL,"Clear history and shelf",privacy_clear,s);APP(p,label("No indexing or telemetry. Connect starts off."));}
