// The editor is modal. Resolve the edge again before recording an undo step.
static void edge_apply(W *button, Board *b) {
    J *edges = field(b->root,"edges");
    guint index = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(button),"edge-index"));
    W *input = g_object_get_data(G_OBJECT(button),"edge-label");
    if (index < len(edges)) {
        checkpoint(b);
        if (input) setj(at(edges,index),"label",js(TXT(input)));
        else json_object_array_del_idx(edges,index,1);
        persist(b);
    }
    dismiss(button);
}

static gboolean edge_edit(Board *b, J *from, J *to) {
    J *edges = field(b->root,"edges");
    for (guint i=0; i<len(edges); i++) {
        J *e = at(edges,i);
        if (!EQ(str(e,"fromNode"),str(from,"id")) || !EQ(str(e,"toNode"),str(to,"id"))) continue;
        W *body = dialog(b->d->s,"Edit connector",380,160);
        W *input = entry("Connector label");
        gtk_entry_set_max_length(GTK_ENTRY(input),MAX(160,g_utf8_strlen(str(e,"label") ?: "",-1)));
        gtk_editable_set_text(GTK_EDITABLE(input),str(e,"label") ?: "");
        APP(body,input);
        W *actions = box(0,8);
        APP(body,actions);
        W *apply = btn(actions,NULL,"Save label",edge_apply,b);
        W *remove = btn(actions,NULL,"Remove connector",edge_apply,b);
        g_object_set_data(G_OBJECT(apply),"edge-index",GUINT_TO_POINTER(i));
        g_object_set_data(G_OBJECT(apply),"edge-label",input);
        g_object_set_data(G_OBJECT(remove),"edge-index",GUINT_TO_POINTER(i));
        gtk_widget_grab_focus(input);
        return TRUE;
    }
    return FALSE;
}

static void draw_edge_label(cairo_t *c, const char *text, double x, double y) {
    if (!text || !*text) return;
    cairo_save(c);
    g_autoptr(PangoLayout) layout = pango_cairo_create_layout(c);
    pango_layout_set_single_paragraph_mode(layout,TRUE);
    pango_layout_set_text(layout,text,-1);
    pango_layout_set_width(layout,180*PANGO_SCALE);
    pango_layout_set_height(layout,-1);
    pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
    int w,h;
    pango_layout_get_pixel_size(layout,&w,&h);
    cairo_set_source_rgba(c,.11,.10,.13,.96);
    cairo_rectangle(c,x-w/2.-6,y-h/2.-3,w+12,h+6);
    cairo_fill(c);
    cairo_set_source_rgb(c,1,.95,.9);
    cairo_move_to(c,x-w/2.,y-h/2.);
    pango_cairo_show_layout(c,layout);
    cairo_restore(c);
}
