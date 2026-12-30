#include <ifaddrs.h>
#include <arpa/inet.h>
typedef struct {
    GSubprocess *p;
    GDataInputStream *lines;
    GWeakRef owner;
    W *directory, *stop, *result, *code, *qr, *approve, *ip, *send, *start, *join;
    char *file, *image;
    gboolean done;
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
    if (g_str_has_prefix(line, "Invite ")) {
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
    const char *dir = TXT(l->directory);
    if (!send && (!g_path_is_absolute(dir) ||
                  (g_file_test(dir, G_FILE_TEST_EXISTS) && !g_file_test(dir, G_FILE_TEST_IS_DIR)))) {
        gtk_label_set_text(GTK_LABEL(l->result), "Enter a full receive directory path");
        return;
    }
    if (!send)
        put("receive-dir", dir);
    if (!host && (!g_str_has_prefix(TXT(l->code), "PR1|") || strlen(TXT(l->code)) > 300)) {
        gtk_label_set_text(GTK_LABEL(l->result), "Paste a valid PRISM invitation");
        return;
    }
    l->image = scratch("pgm");
    l->p = g_subprocess_new(G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE, NULL, exe,
                            "connect", host ? "host" : "join", send ? "send" : "receive",
                            send ? l->file : dir, host ? TXT(l->ip) : NULL, l->image, NULL);
    if (!l->p)
        return;
    if (!host) {
        S(t) = F("%s\n", TXT(l->code));
        g_output_stream_write_all(g_subprocess_get_stdin_pipe(l->p), t, strlen(t), NULL, NULL, NULL);
    }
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
static void connect_panel(Shell *s) {
    W *b = pad(box(1, 12), 12);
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
    APP(header, title("Direct LAN", "chip"));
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
    gtk_expander_set_child(GTK_EXPANDER(network), details);
    Doc *d = current(s);
    l->file = d ? g_strdup(d->path) : NULL;
    S(name) = l->file ? g_path_get_basename(l->file) : NULL;
    S(t) = F("Send %s", name ? name : "");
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
