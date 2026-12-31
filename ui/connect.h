#include <ifaddrs.h>
#include <arpa/inet.h>
typedef struct {
    GSubprocess *p;
    GDataInputStream *lines;
    GWeakRef owner, board_owner;
    W *to_board, *wan, *endpoint;
    gboolean linked, link_requested;
    W *directory, *stop, *result, *code, *qr, *approve, *ip, *send, *start, *join;
    char *file, *image;
    Shell *shell;
    W *resume, *options;
    gboolean done, temporary;
} Link;
static void link_free(void *ptr) {
    Link *l = ptr;
    if (l->p && !l->done)
        g_subprocess_force_exit(l->p);
    if (l->image)
        g_unlink(l->image);
    g_clear_object(&l->lines);
    g_clear_object(&l->p);
    g_weak_ref_clear(&l->owner);
    g_weak_ref_clear(&l->board_owner);
    if (l->temporary) g_unlink(l->file);
    g_free(l->file);
    g_free(l->image);
    g_free(l);
}
static void read_link_line(GObject *in, GAsyncResult *r, void *data) {
    GWeakRef *weak = data;
    g_autoptr(GObject) w = g_weak_ref_get(weak);
    S(line) = g_data_input_stream_read_line_finish(G_DATA_INPUT_STREAM(in), r, NULL, NULL);
    if (w && !g_object_get_data(w, "link"))
        g_clear_object(&w);
    if (!w || !line) {
        if (w) {
            Link *l = g_object_get_data(w, "link");
            l->done = TRUE;
            gtk_widget_hide(l->stop);
            gtk_widget_hide(l->approve);
            gtk_widget_hide(l->qr);
            gtk_editable_set_text(GTK_EDITABLE(l->code), "");
            if (!g_str_has_prefix(gtk_label_get_text(GTK_LABEL(l->result)), "Complete") &&
                !g_str_has_prefix(gtk_label_get_text(GTK_LABEL(l->result)), "Stopped"))
                gtk_label_set_text(GTK_LABEL(l->result), "Expired or disconnected");
        }
        g_weak_ref_clear(weak);
        g_free(weak);
        return;
    }
    Link *l = g_object_get_data(w, "link");
    if (g_str_has_prefix(line,"Published ")) {
        const char *name = line+10;
        g_autoptr(GObject) owner = g_weak_ref_get(&l->board_owner);
        Board *board = owner ? g_object_get_data(owner,"board") : NULL;
        if (l->link_requested && !l->linked && board && *name && *name!='.' && !strpbrk(name,"/\\")) {
            S(path) = g_build_filename(TXT(l->directory),name,NULL);
            if (g_file_test(path,G_FILE_TEST_IS_REGULAR) && !g_file_test(path,G_FILE_TEST_IS_SYMLINK)) {
                add_card(board->d,path,60,60);
                S(saved) = get(board->d->path,NULL);
                l->linked = EQ(saved,encode(board->root));
            }
        }
    } else if (l->link_requested && g_str_has_prefix(line,"Complete")) {
        gtk_label_set_text(GTK_LABEL(l->result),l->linked ? "Complete • linked to Space" : "Complete • file saved, board link not saved");
    } else if (g_str_has_prefix(line, "Invite ")) {
        gtk_editable_set_text(GTK_EDITABLE(l->code), line + 7);
        gtk_picture_set_filename(GTK_PICTURE(l->qr), l->image);
        gtk_widget_show(l->qr);
        gtk_label_set_text(GTK_LABEL(l->result), "Waiting • expires in two minutes");
    } else {
        gtk_label_set_text(GTK_LABEL(l->result), line);
        if (g_str_has_prefix(line, "Approve ")) {
            gtk_widget_show(l->approve);
            gtk_widget_hide(l->qr);
        }
    }
    g_data_input_stream_read_line_async(l->lines, 0, NULL, read_link_line, weak);
}
static void approve_peer(W *w, Link *l) {
    g_output_stream_write_all(g_subprocess_get_stdin_pipe(l->p), "yes\n", 4, NULL, NULL, NULL);
    gtk_widget_hide(w);
}
static void start_peer(W *w, Link *l) {
    gboolean send = gtk_check_button_get_active(GTK_CHECK_BUTTON(l->send)), host = w == l->start;
    l->link_requested = !send && l->to_board && gtk_check_button_get_active(GTK_CHECK_BUTTON(l->to_board));
    const char *dir = TXT(l->directory);
    if (!send && (!g_path_is_absolute(dir) ||
                  (g_file_test(dir, G_FILE_TEST_EXISTS) && !g_file_test(dir, G_FILE_TEST_IS_DIR)))) {
        gtk_label_set_text(GTK_LABEL(l->result), "Enter a full receive directory path");
        return;
    }
    if (!send)
        put("receive-dir", dir);
    gboolean wan = gtk_check_button_get_active(GTK_CHECK_BUTTON(l->wan));
    if (wan && host && !*TXT(l->endpoint)) {
        gtk_label_set_text(GTK_LABEL(l->result),"Enter a public IPv4 address and forwarded port");
        return;
    }
    if (!host && wan != g_str_has_prefix(TXT(l->code),"PR2W|")) {
        gtk_label_set_text(GTK_LABEL(l->result),"Check Internet mode in Network details");
        return;
    }
    if (!host && ((!wan && !g_str_has_prefix(TXT(l->code), "PR1|") && !g_str_has_prefix(TXT(l->code), "PR2|")) || strlen(TXT(l->code)) > 300)) {
        gtk_label_set_text(GTK_LABEL(l->result), "Paste a valid PRISM invitation");
        return;
    }
    l->image = scratch("pgm");
    const char *role = wan ? (host ? "host2w" : "join2w") :
        host ? "host2" : g_str_has_prefix(TXT(l->code),"PR2|") ? "join2" : "join";
    l->p = g_subprocess_new(G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE, NULL, exe,
                            "connect", role, send ? "send" : "receive",
                            send ? l->file : dir, host ? TXT(l->ip) : NULL, l->image, wan ? TXT(l->endpoint) : NULL, NULL);
    if (!l->p)
        return;
    if (!host) {
        S(t) = F("%s\n", TXT(l->code));
        g_output_stream_write_all(g_subprocess_get_stdin_pipe(l->p), t, strlen(t), NULL, NULL, NULL);
    }
    // Collapse setup controls while the QR is visible, including on short displays.
    g_autoptr(GObject) panel=g_weak_ref_get(&l->owner);
    if (panel) for (W *child=NEXT(CHILD(GTK_WIDGET(panel))); child && child!=l->stop; child=NEXT(child))
        gtk_widget_hide(child);
    gtk_widget_hide(l->options);
    gtk_widget_hide(l->start); gtk_widget_hide(l->join);
    gtk_widget_set_sensitive(l->start, FALSE);
    gtk_widget_set_sensitive(l->join, FALSE);
    gtk_widget_set_sensitive(l->directory, FALSE);
    gtk_widget_show(l->stop);
    gtk_widget_set_sensitive(l->send, FALSE);
    gtk_editable_set_editable(GTK_EDITABLE(l->code), FALSE);
    l->lines = g_data_input_stream_new(g_subprocess_get_stdout_pipe(l->p));
    GWeakRef *weak = g_new0(GWeakRef, 1);
    g_autoptr(GObject) owner = g_weak_ref_get(&l->owner);
    g_weak_ref_init(weak, owner);
    g_data_input_stream_read_line_async(l->lines, 0, NULL, read_link_line, weak);
}
static void link_closed(GtkPopover *pop, Shell *s) {
    W *b = gtk_popover_get_child(pop);
    if (b)
        g_object_set_data(G_OBJECT(b), "link", NULL);
    gtk_popover_set_child(pop, NULL);
    gtk_widget_set_tooltip_text(s->link, "Connect • offline");
}
static void stop_peer(W *w, Link *l) {
    if (!l->p || l->done)
        return;
    g_subprocess_force_exit(l->p);
    gtk_widget_hide(w);
    gtk_widget_hide(l->approve);
    gtk_label_set_text(GTK_LABEL(l->result), "Stopped • close to start another transfer");
}
static void link_payload(Link *l,const char *path,const char *title) {
    if (l->temporary) g_unlink(l->file);
    g_free(l->file); l->file=g_strdup(path); l->temporary=TRUE;
    gtk_check_button_set_label(GTK_CHECK_BUTTON(l->send),title);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(l->send),TRUE);
    gtk_widget_show(l->send);
    gtk_label_set_text(GTK_LABEL(l->result),"Ready • create or join an invitation");
}
static void bundle_ready(GObject *source,GAsyncResult *res,gpointer data) {
    g_autoptr(GObject) panel=data;
    Link *l=g_object_get_data(panel,"link");
    const char *path=g_object_get_data(source,"output");
    gboolean ok=g_subprocess_wait_check_finish(G_SUBPROCESS(source),res,NULL);
    if (!l || l->p || !ok) {
        g_unlink(path);
        if (l && !l->p) gtk_label_set_text(GTK_LABEL(l->result),"Check sizes, links and read permissions");
        return;
    }
    link_payload(l,path,"Send selected files as ZIP");
}
static void link_bundle(W *w,Link *l) {
    g_autoptr(GPtrArray) files=file_snapshot(l->shell);
    if (!files->len || files->len>4096 || l->p) return;
    S(path)=F("%s/PRISM-%ld.zip",temp,(long)g_get_real_time());
    g_autoptr(GPtrArray) args=g_ptr_array_new();
    g_ptr_array_add(args,exe); g_ptr_array_add(args,"convert"); g_ptr_array_add(args,"bundle");
    g_ptr_array_add(args,path);
    for(guint i=0;i<files->len;i++) g_ptr_array_add(args,files->pdata[i]);
    g_ptr_array_add(args,NULL);
    g_autoptr(GSubprocess) p=g_subprocess_newv((const char *const *)args->pdata,G_SUBPROCESS_FLAGS_NONE,NULL);
    if(!p) return;
    gtk_label_set_text(GTK_LABEL(l->result),"Preparing ZIP • excludes hidden entries");
    g_object_set_data_full(G_OBJECT(p),"output",g_strdup(path),g_free);
    g_subprocess_wait_check_async(p,NULL,bundle_ready,g_weak_ref_get(&l->owner));
}
#include "handoff.h"
static void link_clipboard(GObject *source,GAsyncResult *result,gpointer data) {
    g_autoptr(GObject) panel=data;
    Link *l=g_object_get_data(panel,"link");
    S(text)=gdk_clipboard_read_text_finish(GDK_CLIPBOARD(source),result,NULL);
    if (!l || l->p) return;
    S(path)=F("%s/Clipboard-%ld.txt",temp,(long)g_get_real_time());
    if (text && *text && strlen(text)<=65536 && g_file_set_contents(path,text,-1,NULL))
        link_payload(l,path,"Send clipboard text");
    else gtk_label_set_text(GTK_LABEL(l->result),"Choose plain text up to 64 KiB");
}
static void link_copy(W *w, Link *l) {
    if (!l->p) gdk_clipboard_read_text_async(gtk_widget_get_clipboard(w),NULL,link_clipboard,g_weak_ref_get(&l->owner));
}
static void show_connect_history(W *w, Shell *s) {
    (void)w;
    S(path) = g_build_filename(g_get_user_data_dir(), "prism", "connect-history.jsonl", NULL);
    S(raw) = NULL;
    W *host = dialog(s, "Direct transfer history", 560, 420);
    W *col = box(1, 6);
    APP(host, grow(scroll(col)));
    if (!g_file_get_contents(path, &raw, NULL, NULL) || !*raw) {
        APP(col, cl(label("No direct PR1/PR2 transfers recorded yet."), "muted"));
        return;
    }
    g_auto(GStrv) lines = g_strsplit(raw, "\n", -1);
    int n = g_strv_length(lines);
    int shown = 0;
    for (int i = n - 1; i >= 0 && shown < 100; i--) {
        if (!*lines[i]) continue;
        J *e = json_tokener_parse(lines[i]);
        if (!e) continue;
        const char *dir = json_object_get_string(json_object_object_get(e, "direction"));
        const char *name = json_object_get_string(json_object_object_get(e, "name"));
        const char *sha = json_object_get_string(json_object_object_get(e, "sha256"));
        gint64 sz = json_object_get_int64(json_object_object_get(e, "size"));
        gint64 ts = json_object_get_int64(json_object_object_get(e, "time"));
        g_autoptr(GDateTime) dt = g_date_time_new_from_unix_local(ts);
        S(stamp) = dt ? g_date_time_format(dt, "%Y-%m-%d %H:%M") : g_strdup("");
        S(row) = F("%s  ·  %s  ·  %s  (%" G_GINT64_FORMAT " B, %.8s)",
                   stamp, dir ?: "", name ?: "", sz, sha ?: "");
        W *lbl = label(row);
        gtk_label_set_selectable(GTK_LABEL(lbl), TRUE);
        APP(col, lbl);
        json_object_put(e);
        shown++;
    }
}
static void wireless_library(W *button, Shell *s) {
    S(dir) = g_path_get_dirname(exe);
    S(tool) = g_build_filename(dir,"prism-wireless",NULL);
    g_autoptr(GSubprocess) peer = g_subprocess_new(G_SUBPROCESS_FLAGS_NONE,NULL,tool,NULL);
    if (peer) gtk_popover_popdown(GTK_POPOVER(s->pop));
    else msg(s,"Install PRISM Wireless alongside the desktop executable");
}
static void connect_panel(Shell *s) {
    W *b = pad(box(1, 6), 9);
    GtkPopover *pop = GTK_POPOVER(s->pop);
    gtk_popover_set_child(pop, b);
    gtk_widget_set_size_request(b, 345, -1);
    Link *l = g_new0(Link, 1);
    g_weak_ref_init(&l->owner, b);
    g_object_set_data_full(G_OBJECT(b), "link", l, link_free);
    W *header = box(0, 10);
    APP(b, header);
    APP(header, cl(icon("network-transmit-receive-symbolic"), "filemark"));
    APP(header, wide(title("Connect", "title")));
    APP(header, title("LAN / VPN", "chip"));
    btn(b,NULL,"Pair or resume wireless library",wireless_library,s);
    btn(b,NULL,"Direct transfer history",show_connect_history,s);
    l->shell=s;
    l->ip = entry("Private IPv4 address");
    struct ifaddrs *list = NULL;
    if (!getifaddrs(&list)) {
        for (struct ifaddrs *i = list; i; i = i->ifa_next)
            if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET) {
                char addr[INET_ADDRSTRLEN];
                inet_ntop(AF_INET, &((struct sockaddr_in *)i->ifa_addr)->sin_addr, addr, sizeof addr);
                if (!g_str_has_prefix(addr, "127."))
                    gtk_editable_set_text(GTK_EDITABLE(l->ip), addr);
            }
        freeifaddrs(list);
    }
    W *network = gtk_expander_new("This device  ·  Network details");
    APP(b, network);
    W *details = box(1, 6);
    APP(details, label(g_get_host_name()));
    APP(details, l->ip);
    l->wan=gtk_check_button_new_with_label("Internet • direct transfer");
    APP(details,l->wan);
    APP(details,l->endpoint=entry("Host only • public IPv4:port"));
    APP(details,label("Requires an existing same-port TCP forward."));
    gtk_expander_set_child(GTK_EXPANDER(network), details);
    Doc *d = current(s);
    g_weak_ref_init(&l->board_owner,d && d->board ? d->root : NULL);
    if (d && d->board) {
        S(caption) = F("Link received file to %s",d->path);
        l->to_board = gtk_check_button_new_with_label(caption);
        APP(b,l->to_board);
    }
    l->file = d ? g_strdup(d->path) : NULL;
    S(name) = l->file ? g_path_get_basename(l->file) : NULL;
    S(shortname)=name ? g_utf8_substring(name,0,MIN(35,g_utf8_strlen(name,-1))) : NULL;
    S(t) = F("Send %s%s", shortname ?: "", name && !EQ(name,shortname) ? "…" : "");
    l->send = gtk_check_button_new_with_label(t);
    if (l->file && g_file_test(l->file, G_FILE_TEST_IS_REGULAR))
        APP(b, l->send);
    else {
        APP(b, l->send);
        gtk_widget_hide(l->send);
    }
    const char *downloads = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
    S(default_dir) = g_build_filename(downloads ?: g_get_home_dir(), "PRISM Incoming", NULL);
    S(directory) = get("receive-dir", default_dir);
    APP(b, title("Receive directory", "muted"));
    APP(b, l->directory = entry("Full directory path"));
    gtk_editable_set_text(GTK_EDITABLE(l->directory), directory);
    l->options=box(0,4);
    APP(b,l->options);
    btn(l->options,NULL,"Clipboard text",link_copy,l);
    if (d && d->pdf) {
        btn(l->options,NULL,"Send page",reading_prepare,l);
        l->resume=btn(l->options,NULL,"Continue",reading_prepare,l);
    }
    if (first_file(s)!=GTK_INVALID_LIST_POSITION) {
        W *batch=btn(b,NULL,"Bundle Files selection • up to 500 MiB",link_bundle,l);
        gtk_widget_set_tooltip_text(batch,"Includes visible subfolders. Hidden entries skipped, symbolic links rejected.");
    }
    l->stop = btn(b, NULL, "Cancel transfer", stop_peer, l);
    gtk_widget_hide(l->stop);
    l->start = btn(b, NULL, "Create private invitation", start_peer, l);
    gtk_widget_remove_css_class(l->start, "flat");
    cl(l->start, "primary");
    W *r = box(0, 5);
    APP(b, r);
    l->code = entry("Paste a device invitation");
    APP(r, wide(l->code));
    l->join = btn(r, NULL, "Join", start_peer, l);
    l->qr = gtk_picture_new();
    gtk_picture_set_can_shrink(GTK_PICTURE(l->qr),TRUE);
    APP(b, l->qr);
    gtk_widget_set_size_request(l->qr, 240, 240);
    gtk_widget_hide(l->qr);
    l->result = label("Offline  ·  No active transfer");
    APP(b, cl(l->result, "accent"));
    l->approve = btn(b, NULL, "Codes match • approve transfer", approve_peer, l);
    gtk_widget_hide(l->approve);
    APP(b, title("Compare codes before approval. Close to stop.", "mini"));
    gtk_popover_popup(pop);
}
