static const char*themes[]={"Burgundy Noir","Amethyst Smoke","Espresso Glass","Graphite Frost","Obsidian","Ivory Mist","Lavender Pearl","Moss & Stone","System Adaptive",NULL};
typedef struct {char*base,*tint,*glow,*ink,*accent;gboolean dark;} Palette;
static Palette colors[]={
 {"#190f16","#34202b","#7e304b","#f4ebe8","#f2ac9f",1},
 {"#171421","#322b43","#674d90","#f1eafa","#c8aff6",1},
 {"#1d1410","#3b2b23","#864b29","#faefdf","#efba84",1},
 {"#16171a","#2c3035","#454c56","#f0f2f5","#c8d2de",1},
 {"#060607","#101012","#141417","#fafafa","#e4e4ed",1},
 {"#fbf7f1","#f4e8dc","#edbfb4","#39222a","#933b54",0},
 {"#f8f7fc","#ebe8f4","#cebfe9","#302945","#675394",0},
 {"#171c18","#2c352c","#51614c","#f0efdf","#c8d5a3",1}};
static Palette active;
static gboolean system_dark(void){
 GSettingsSchemaSource*source=g_settings_schema_source_get_default();g_autoptr(GSettingsSchema)schema=source?g_settings_schema_source_lookup(source,"org.gnome.desktop.interface",TRUE):NULL;
 if(schema&&g_settings_schema_has_key(schema,"color-scheme")){g_autoptr(GSettings)s=g_settings_new_full(schema,NULL,NULL);S(v)=g_settings_get_string(s,"color-scheme");return EQ(v,"prefer-dark");}return FALSE;}
static gboolean composite(void){GdkDisplay*d=gdk_display_get_default();return gdk_display_is_composited(d)&&gdk_display_is_rgba(d);}
static void style(void){
 int i=CLAMP(pref("material-theme",0),0,8);if(i==8)i=system_dark()?0:5;
 active=colors[i];Palette p=active;
 int mode=pref("glass-mode",0);gboolean native=mode==1&&composite(),solid=mode==3||pref("contrast",0);
 g_object_set(gtk_settings_get_default(),"gtk-application-prefer-dark-theme",p.dark,"gtk-enable-animations",pref("motion",1)!=0,NULL);
 S(accent)=get("custom-accent",p.accent);S(tint)=get("custom-tint",p.tint);
 GdkRGBA c;if(!gdk_rgba_parse(&c,accent)){g_free(accent);accent=g_strdup(p.accent);}if(!gdk_rgba_parse(&c,tint)){g_free(tint);tint=g_strdup(p.tint);}
 int radius=pref("radius",10),font=pref("font",10);
 GString*sheet=g_string_new("");
 g_string_append_printf(sheet,"@define-color base %s;@define-color tint %s;@define-color glow %s;@define-color accent %s;@define-color ink %s;@define-color mist %s;",p.base,tint,p.glow,accent,p.ink,p.dark?"#ffefeb":"#643f57");
 g_string_append_len(sheet,(char*)prism_css,prism_css_len);
 g_string_append_printf(sheet,"window.prism,window.sheet {font-size:%dpt;font-family:\"%s\",sans-serif;} .prism button,.sheet button,.prism entry,.sheet entry {border-radius:%dpx;transition-duration:%dms;} .prism image { -gtk-icon-size:%dpx; }",font,pref("font-choice",0)?"DejaVu Sans":"Ubuntu Sans",radius,pref("motion",1)?pref("speed",160):0,pref("icons",16));
 #define opacity(k,v) (solid?1.0:pref(k,v)*.01)
 char a[32],b[32],h[32],t[32],e[32],sh[32],br[32];
 #define dec(buf,n) g_ascii_formatd(buf,sizeof buf,"%.2f",n)
 g_string_append_printf(sheet,"window.prism {background-color:alpha(@base,%s);} .prism .side {background-color:alpha(@base,%s);} .prism .bar {background-color:alpha(@tint,%s);} .prism notebook>header tab:checked {background-color:alpha(@mist,%s);} .prism .glass {border-color:alpha(@mist,%s);box-shadow:0 4px 14px alpha(black,%s);border-radius:%dpx;} .prism .nav {min-height:%dpx;}",
 dec(a,native?opacity("opacity",82):1.),dec(b,opacity("side-alpha",24)),dec(h,opacity("toolbar-alpha",45)),dec(t,solid?.18:opacity("tabs-alpha",11)),dec(e,opacity("edge",16)),dec(sh,pref("shadow",10)*.01),radius+3,pref("compact",0)?19:25);
 if(solid)g_string_append(sheet,"window.prism,.prism .side {background-image:none;} .prism .muted,.prism .mini{color:@ink;}");
 else if(!native)g_string_append_printf(sheet,"window.prism{background-image:radial-gradient(ellipse at 62%% 15%%,alpha(@glow,%s),transparent 63%%),radial-gradient(ellipse at 12%% 96%%,alpha(@glow,.27),transparent 48%%),linear-gradient(125deg,alpha(@tint,.65),transparent 84%%);}",dec(br,pref("brightness",48)*.01));
 gtk_css_provider_load_from_string(css,sheet->str);g_string_free(sheet,TRUE);}
static void tune(W*w,GParamSpec*p,Shell*s){
 char*k=g_object_get_data(G_OBJECT(w),"key");int value=GTK_IS_SWITCH(w)?gtk_switch_get_active(GTK_SWITCH(w)):GTK_IS_DROP_DOWN(w)?gtk_drop_down_get_selected(GTK_DROP_DOWN(w)):gtk_range_get_value(GTK_RANGE(w));num(k,value);style();if(EQ(k,"width"))gtk_paned_set_position(GTK_PANED(s->split),value);}
static void setting(W*b,Shell*s,const char*name,const char*k,int def,int min,int max){
 W*r=box(0,10);APP(b,r);APP(r,wide(label(name)));W*w;
 if(EQ(k,"material-theme")||EQ(k,"glass-mode")||EQ(k,"startup")){const char*modes[]={"Automatic","Native alpha","Soft Glass","Solid",NULL};const char*startup[]={"Home","Restore session","Last folder","Empty window",NULL};w=gtk_drop_down_new_from_strings(EQ(k,"startup")?startup:EQ(k,"glass-mode")?modes:themes);gtk_drop_down_set_selected(GTK_DROP_DOWN(w),pref(k,def));ON(w,"notify::selected",tune,s);}
 else if(max){w=gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL,min,max,1);gtk_widget_set_size_request(w,180,-1);gtk_range_set_value(GTK_RANGE(w),pref(k,def));}
 else{w=gtk_switch_new();gtk_switch_set_active(GTK_SWITCH(w),pref(k,def));ON(w,"notify::active",tune,s);}
 APP(r,w);g_object_set_data(G_OBJECT(w),"key",(void*)k);}
static void scale_change(W*w,Shell*s){tune(w,NULL,s);}
static void reset_style(W*w,Shell*s){sqlite3_exec(db,"DELETE FROM state WHERE k IN ('material-theme','glass-mode','edge','speed','toolbar-alpha','tabs-alpha','radius','brightness','icons','contrast','font-choice','shadow','custom-accent','custom-tint','opacity','side-alpha','font','width','accent','compact','motion','board-dark')",NULL,NULL,NULL);style();gtk_paned_set_position(GTK_PANED(s->split),202);dismiss(w);}
static void privacy_clear(W*w,Shell*s){sqlite3_exec(db,"DELETE FROM state WHERE k LIKE 'recent:%' OR k IN ('session','closed','shelf')",NULL,NULL,NULL);recent(s);msg(s,"Recent files, shelf and session cleared");}
static void settings(Shell*s){
 W*b=dialog(s,"Settings",550,560),*n=gtk_notebook_new();APP(b,grow(n));W*a=pad(box(1,12),14);gtk_notebook_append_page(GTK_NOTEBOOK(n),scroll(a),label("Appearance"));
 APP(a,cl(pad(label("PRISM     /     Appearance Studio"),16),"glass"));setting(a,s,"Theme","material-theme",0,0,0);setting(a,s,"Material","glass-mode",0,0,0);
 APP(a,cl(label(composite()?"Native alpha available • no compositor blur":"Native alpha unavailable • Soft Glass fallback"),"mini"));
 setting(a,s,"Native opacity","opacity",82,65,100);setting(a,s,"Sidebar opacity","side-alpha",24,0,100);setting(a,s,"Toolbar opacity","toolbar-alpha",45,0,100);setting(a,s,"Tab opacity","tabs-alpha",11,4,40);setting(a,s,"Sidebar width","width",202,170,320);setting(a,s,"Type size","font",10,9,17);
 setting(a,s,"Larger glyphs • DejaVu Sans","font-choice",0,0,0);setting(a,s,"Icons","icons",16,14,23);setting(a,s,"Corners","radius",10,1,18);setting(a,s,"Edge highlights","edge",16,0,50);setting(a,s,"Shadows","shadow",10,0,35);setting(a,s,"Ambient light","brightness",48,0,95);setting(a,s,"High contrast","contrast",0,0,0);setting(a,s,"Transition time (ms)","speed",160,120,220);setting(a,s,"Compact controls","compact",0,0,0);setting(a,s,"Animations","motion",1,0,0);setting(a,s,"Midnight board","board-dark",0,0,0);
 for(W*r=CHILD(a);r;r=NEXT(r)){W*w=gtk_widget_get_last_child(r);if(GTK_IS_SCALE(w))ON(w,"value-changed",scale_change,s);}
 btn(a,NULL,"Reset appearance",reset_style,s);
 W*e=pad(box(1,8),12);gtk_notebook_append_page(GTK_NOTEBOOK(n),e,label("File Engines"));
 S(ver)=F("GTK %d.%d.%d   •   SQLite %s",gtk_get_major_version(),gtk_get_minor_version(),gtk_get_micro_version(),sqlite3_libversion());APP(e,label(ver));
 const char*eng[]={"qpdf","pdftocairo","pdftotext","libreoffice","bwrap","ffmpeg","tesseract",NULL};
 for(int i=0;eng[i];i++){S(p)=g_find_program_in_path(eng[i]);S(t)=F("%s    %s",eng[i],p?"•  Installed":"•  Missing");APP(e,label(t));}
 APP(e,label("Transparency depends on compositor • no blur"));
 W*p=pad(box(1,12),12);gtk_notebook_append_page(GTK_NOTEBOOK(n),p,label("Privacy"));
 setting(p,s,"Record recent files and session","history",1,0,0);setting(p,s,"Start on","startup",0,0,0);setting(p,s,"Power user tools","power",0,0,0);
 btn(p,NULL,"Clear history and shelf",privacy_clear,s);APP(p,label("No indexing or telemetry. Connect starts off."));}
