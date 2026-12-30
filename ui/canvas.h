#include <json-c/json.h>
typedef struct json_object J;
#define field json_object_object_get
#define setj json_object_object_add
#define js json_object_new_string
#define jd json_object_new_double
#define val(o,k) json_object_get_double(field(o,k))
#define str(o,k) json_object_get_string(field(o,k))
#define at json_object_array_get_idx
#define len(a) json_object_array_length(a)
#define push json_object_array_add
#define encode(o) json_object_to_json_string_ext(o,JSON_C_TO_STRING_PLAIN)
typedef struct{Doc*d;J*root,*nodes,*item;double x,y,z,ox,oy;W*area,*note,*pen;GQueue undo,redo;} Board;
static void board_free(void*p){Board*b=p;json_object_put(b->root);g_queue_clear_full(&b->undo,g_free);g_queue_clear_full(&b->redo,g_free);g_free(b);}
static void persist(Board*b){put(b->d->path,encode(b->root));gtk_widget_queue_draw(b->area);}
static void checkpoint(Board*b){g_queue_push_head(&b->undo,g_strdup(encode(b->root)));if(b->undo.length>32)g_free(g_queue_pop_tail(&b->undo));g_queue_clear_full(&b->redo,g_free);}
static void history(W*w,Board*b){
 gboolean undo=EQ(gtk_widget_get_tooltip_text(w),"Undo");GQueue*q=undo?&b->undo:&b->redo;
 S(t)=g_queue_pop_head(q);if(!t)return;g_queue_push_head(undo?&b->redo:&b->undo,g_strdup(encode(b->root)));
 json_object_put(b->root);b->root=json_tokener_parse(t);b->nodes=field(b->root,"nodes");b->item=NULL;persist(b);}
static void add_card(Doc*d,const char*p,double x,double y){
 Board*b=d->board;checkpoint(b);J*n=json_object_new_object();S(id)=g_uuid_string_random();
 setj(n,"id",js(id));setj(n,"x",jd(x/b->z-b->x));setj(n,"y",jd(y/b->z-b->y));setj(n,"width",jd(215));setj(n,"height",jd(112));
 setj(n,"type",js(p?"file":"text"));if(p)setj(n,"file",js(p));else setj(n,"text",js(TXT(b->note)));
 push(b->nodes,n);persist(b);}
static void add_note(W*w,Board*b){if(*TXT(b->note)){add_card(b->d,NULL,65+len(b->nodes)%3*232,65+len(b->nodes)%6/3*132);gtk_editable_set_text(GTK_EDITABLE(b->note),"");}}
static void rounded(cairo_t*c,double x,double y,double w,double h){
 cairo_new_sub_path(c);cairo_arc(c,x+w-13,y+13,13,-G_PI_2,0);cairo_arc(c,x+w-13,y+h-13,13,0,G_PI_2);cairo_arc(c,x+13,y+h-13,13,G_PI_2,G_PI);cairo_arc(c,x+13,y+13,13,G_PI,3*G_PI_2);cairo_close_path(c);}
static void paint_board(GtkDrawingArea*a,cairo_t*c,int w,int h,void*data){
 Board*b=data;double z=b->z;gboolean dark=pref("board-dark",0);
 cairo_set_source_rgb(c,dark?.1:.95,dark?.13:.96,dark?.2:.99);cairo_paint(c);
 double gap=MAX(12,24*z);cairo_set_source_rgba(c,.38,.5,.72,.4);
 for(double i=fmod(b->x*z,gap);i<w;i+=gap)for(double j=fmod(b->y*z,gap);j<h;j+=gap)cairo_rectangle(c,i,j,1.5,1.5);cairo_fill(c);
 cairo_scale(c,z,z);cairo_translate(c,b->x,b->y);
 for(size_t i=0;i<len(b->nodes);i++){
 J*n=at(b->nodes,i);double x=val(n,"x"),y=val(n,"y");J*ink=field(n,"prismInk");
 if(ink){cairo_set_source_rgb(c,.27,.42,.91);cairo_set_line_width(c,3);cairo_set_line_cap(c,CAIRO_LINE_CAP_ROUND);cairo_set_line_join(c,CAIRO_LINE_JOIN_ROUND);
 for(size_t k=0;k+1<len(ink);k+=2)cairo_line_to(c,json_object_get_double(at(ink,k))+x,json_object_get_double(at(ink,k+1))+y);cairo_stroke(c);continue;}
 if(x+b->x+215<0||y+b->y+112<0||x+b->x>w/z||y+b->y>h/z)continue;
 const char*f=str(n,"file");rounded(c,x,y+4,215,112);cairo_set_source_rgba(c,.12,.15,.28,.09);cairo_fill(c);
 rounded(c,x,y,215,112);cairo_set_source_rgb(c,f?.99:1,f?.99:.94,f?1:.73);cairo_fill_preserve(c);cairo_set_source_rgba(c,.2,.34,.55,.22);cairo_stroke(c);
 if(z<.28)continue;
 S(name)=f?g_path_get_basename(f):g_strdup(str(n,"text"));
 g_autoptr(PangoLayout)l=pango_cairo_create_layout(c);
 pango_layout_set_width(l,182*PANGO_SCALE);pango_layout_set_height(l,54*PANGO_SCALE);pango_layout_set_ellipsize(l,PANGO_ELLIPSIZE_END);
 cairo_set_source_rgb(c,.26,.35,.64);cairo_move_to(c,x+16,y+13);pango_layout_set_text(l,f?"Linked file":"Note",-1);pango_cairo_show_layout(c,l);
 cairo_set_source_rgb(c,.1,.14,.24);cairo_move_to(c,x+16,y+42);pango_layout_set_text(l,name,-1);pango_cairo_show_layout(c,l);}
}
static J*hit(Board*b,double x,double y){
 x=x/b->z-b->x;y=y/b->z-b->y;
 for(int i=(int)len(b->nodes)-1;i>=0;i--){J*n=at(b->nodes,i);double a=x-val(n,"x"),c=y-val(n,"y");if(!field(n,"prismInk")&&a>=0&&c>=0&&a<=215&&c<=112)return n;}return NULL;}
static void drag_begin(GtkGestureDrag*g,double x,double y,Board*b){
 b->item=hit(b,x,y);
 if(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->pen))){
 checkpoint(b);J*n=b->item=json_object_new_object(),*a=json_object_new_array();S(id)=g_uuid_string_random();setj(n,"type",js("text"));setj(n,"text",js(""));setj(n,"id",js(id));setj(n,"width",jd(1));setj(n,"height",jd(1));setj(n,"x",jd(x/b->z-b->x));setj(n,"y",jd(y/b->z-b->y));setj(n,"prismInk",a);push(a,jd(0));push(a,jd(0));push(b->nodes,n);return;}
 if(b->item){checkpoint(b);b->ox=val(b->item,"x");b->oy=val(b->item,"y");}else{b->ox=b->x;b->oy=b->y;}}
static void drag_update(GtkGestureDrag*g,double x,double y,Board*b){
 x/=b->z;y/=b->z;
 if(b->item){J*a=field(b->item,"prismInk");if(a){push(a,jd(x));push(a,jd(y));}else{setj(b->item,"x",jd(b->ox+x));setj(b->item,"y",jd(b->oy+y));}}
 else{b->x=b->ox+x;b->y=b->oy+y;}gtk_widget_queue_draw(b->area);}
static void drag_end(GtkGestureDrag*g,double x,double y,Board*b){if(b->item)persist(b);b->item=NULL;}
static void dbl(GtkGestureClick*g,int count,double x,double y,Board*b){if(count!=2)return;J*n=hit(b,x,y);if(n&&field(n,"file"))open_path(b->d->s,str(n,"file"));}
static gboolean wheel(GtkEventControllerScroll*c,double dx,double dy,Board*b){
 double z=CLAMP(b->z*exp(-dy*.12),.12,5);double scale=(1/z-1/b->z)/2;b->x+=gtk_widget_get_width(b->area)*scale;b->y+=gtk_widget_get_height(b->area)*scale;b->z=z;gtk_widget_queue_draw(b->area);return TRUE;}
static gboolean drop_files(GtkDropTarget*t,const GValue*v,double x,double y,Shell*s){
 Doc*d=current(s);GSList*list=gdk_file_list_get_files(g_value_get_boxed(v));int count=0;
 for(GSList*i=list;i&&count<64;i=i->next,count++){S(p)=g_file_get_path(i->data);if(!p)continue;
 if(d&&d->board)add_card(d,p,x+count*24,y+count*40);else open_path(s,p);}
 if(count>1&&(!d||!d->board))msg(s,"Drop opened • Ctrl+Shift+E to combine or convert files");return TRUE;}
static void board_open(Shell*s,const char*name){
 for(int i=0;i<gtk_notebook_get_n_pages(GTK_NOTEBOOK(s->tabs));i++){Doc*t=g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(s->tabs),i)),"doc");if(EQ(t->path,name)){gtk_notebook_set_current_page(GTK_NOTEBOOK(s->tabs),i);return;}}
 Doc*d=tab(s,name,"Space");Board*b=d->board=g_new0(Board,1);b->d=d;b->z=1;
 S(json)=get(name,"{\"nodes\":[],\"edges\":[],\"prismVersion\":1}");b->root=json_tokener_parse(json);if(!b->root){msg(s,"Damaged board");g_free(b);d->board=NULL;return;}b->nodes=field(b->root,"nodes");
 g_object_set_data_full(G_OBJECT(d->root),"board",b,board_free);
 W*r=d->bar;b->note=entry("Write a sticky note…");APP(r,wide(b->note));ON(b->note,"activate",add_note,b);btn(r,"list-add-symbolic","Add note",add_note,b);
 b->pen=gtk_toggle_button_new_with_label("Pen");APP(r,b->pen);btn(r,"edit-undo-symbolic","Undo",history,b);btn(r,"edit-redo-symbolic","Redo",history,b);cmd(r,s,NULL,"From shelf","Place shelf");
 W*a=b->area=gtk_drawing_area_new();APP(d->root,grow(a));gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(a),paint_board,b,NULL);
 GtkGesture*g=gtk_gesture_drag_new();ON(g,"drag-begin",drag_begin,b);ON(g,"drag-update",drag_update,b);ON(g,"drag-end",drag_end,b);gtk_widget_add_controller(a,GTK_EVENT_CONTROLLER(g));
 g=gtk_gesture_click_new();ON(g,"pressed",dbl,b);gtk_widget_add_controller(a,GTK_EVENT_CONTROLLER(g));
 GtkEventController*c=gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_VERTICAL);ON(c,"scroll",wheel,b);gtk_widget_add_controller(a,c);
 msg(s,"Drag to pan   /   Scroll to zoom   /   Double-click a link to open");}
