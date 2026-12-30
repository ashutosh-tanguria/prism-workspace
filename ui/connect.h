#include <ifaddrs.h>
#include <arpa/inet.h>
typedef struct {GSubprocess*p;GDataInputStream*lines;GWeakRef owner;W*result,*code,*qr,*approve,*ip,*send,*start,*join;char*file,*image;gboolean done;} Link;
static void link_free(void*ptr){Link*l=ptr;if(l->p&&!l->done)g_subprocess_force_exit(l->p);if(l->image)g_unlink(l->image);g_clear_object(&l->lines);g_clear_object(&l->p);g_weak_ref_clear(&l->owner);g_free(l->file);g_free(l->image);g_free(l);}
static void read_link_line(GObject*in,GAsyncResult*r,void*data){
 GWeakRef*weak=data;g_autoptr(GObject)w=g_weak_ref_get(weak);
 S(line)=g_data_input_stream_read_line_finish(G_DATA_INPUT_STREAM(in),r,NULL,NULL);
 if(!w||!line){if(w){Link*l=g_object_get_data(w,"link");l->done=TRUE;gtk_widget_hide(l->approve);gtk_widget_hide(l->qr);gtk_editable_set_text(GTK_EDITABLE(l->code),"");if(!l->done||g_str_has_prefix(gtk_label_get_text(GTK_LABEL(l->result)),"Waiting"))gtk_label_set_text(GTK_LABEL(l->result),"Expired or disconnected");}g_weak_ref_clear(weak);g_free(weak);return;}
 Link*l=g_object_get_data(w,"link");
 if(g_str_has_prefix(line,"Invite ")){gtk_editable_set_text(GTK_EDITABLE(l->code),line+7);gtk_picture_set_filename(GTK_PICTURE(l->qr),l->image);gtk_widget_show(l->qr);gtk_label_set_text(GTK_LABEL(l->result),"Waiting • expires in two minutes");}
 else {gtk_label_set_text(GTK_LABEL(l->result),line);if(g_str_has_prefix(line,"Approve ")){gtk_widget_show(l->approve);gtk_widget_hide(l->qr);}}
 g_data_input_stream_read_line_async(l->lines,0,NULL,read_link_line,weak);}
static void approve_peer(W*w,Link*l){g_output_stream_write_all(g_subprocess_get_stdin_pipe(l->p),"yes\n",4,NULL,NULL,NULL);gtk_widget_hide(w);}
static void start_peer(W*w,Link*l){
 gboolean send=gtk_check_button_get_active(GTK_CHECK_BUTTON(l->send)),host=w==l->start;
 S(dir)=g_build_filename(g_get_home_dir(),"Downloads","PRISM Incoming",NULL);
 if(!host&&(!g_str_has_prefix(TXT(l->code),"PR1|")||strlen(TXT(l->code))>300)){gtk_label_set_text(GTK_LABEL(l->result),"Paste a valid PRISM invitation");return;}
 l->image=scratch("pgm");
 l->p=g_subprocess_new(G_SUBPROCESS_FLAGS_STDIN_PIPE|G_SUBPROCESS_FLAGS_STDOUT_PIPE,NULL,exe,"connect",host?"host":"join",send?"send":"receive",send?l->file:dir,host?TXT(l->ip):NULL,l->image,NULL);
 if(!l->p)return;
 if(!host){S(t)=F("%s\n",TXT(l->code));g_output_stream_write_all(g_subprocess_get_stdin_pipe(l->p),t,strlen(t),NULL,NULL,NULL);}
 gtk_widget_set_sensitive(l->start,FALSE);gtk_widget_set_sensitive(l->join,FALSE);gtk_widget_set_sensitive(l->send,FALSE);gtk_editable_set_editable(GTK_EDITABLE(l->code),FALSE);
 l->lines=g_data_input_stream_new(g_subprocess_get_stdout_pipe(l->p));GWeakRef*weak=g_new0(GWeakRef,1);g_weak_ref_init(weak,G_OBJECT(gtk_widget_get_root(w)));
 g_data_input_stream_read_line_async(l->lines,0,NULL,read_link_line,weak);}
static void connect_panel(Shell*s){
 W*b=dialog(s,"PRISM Connect  •  Direct LAN",490,360);W*root=GTK_WIDGET(gtk_widget_get_root(b));Link*l=g_new0(Link,1);g_weak_ref_init(&l->owner,root);g_object_set_data_full(G_OBJECT(root),"link",l,link_free);
 APP(b,label(g_get_host_name()));l->ip=entry("Private IPv4 address");APP(b,l->ip);
 struct ifaddrs*list=NULL;if(!getifaddrs(&list)){for(struct ifaddrs*i=list;i;i=i->ifa_next)if(i->ifa_addr&&i->ifa_addr->sa_family==AF_INET){
 char addr[INET_ADDRSTRLEN];inet_ntop(AF_INET,&((struct sockaddr_in*)i->ifa_addr)->sin_addr,addr,sizeof addr);if(!g_str_has_prefix(addr,"127."))gtk_editable_set_text(GTK_EDITABLE(l->ip),addr);}freeifaddrs(list);}
 Doc*d=current(s);l->file=d?g_strdup(d->path):NULL;
 l->send=gtk_check_button_new_with_label("Send active file • unchecked receives one file");APP(b,l->send);gtk_widget_set_sensitive(l->send,l->file&&g_file_test(l->file,G_FILE_TEST_IS_REGULAR));
 APP(b,label("Receives into ~/Downloads/PRISM Incoming"));
 l->code=entry("Paste a private invitation to join");APP(b,l->code);
 W*r=box(0,6);APP(b,r);l->start=btn(r,NULL,"Create invitation",start_peer,l);l->join=btn(r,NULL,"Join",start_peer,l);
 l->qr=gtk_picture_new();APP(b,l->qr);gtk_widget_hide(l->qr);
 l->result=label("Offline • compare codes before approval");APP(b,l->result);l->approve=btn(b,NULL,"Codes match • approve transfer",approve_peer,l);gtk_widget_hide(l->approve);
 APP(b,label("Close to stop. Never share a code publicly."));}
