// Rebuild the hierarchy on demand so undo, rename and removed cards cannot
// leave a stale node pointer in a navigation control.
static void collection_focus(W *button, Board *b) {
    const char *group = g_object_get_data(G_OBJECT(button),"group");
    S(prefix) = F("%s/",group);
    BoardRect bounds = {G_MAXDOUBLE,G_MAXDOUBLE,-G_MAXDOUBLE,-G_MAXDOUBLE};
    for (size_t j=0; j<len(b->nodes); ++j) {
        J *node = at(b->nodes,j);
        const char *path = str(node,"prismCollection");
        if (!path || (!EQ(path,group) && !g_str_has_prefix(path,prefix))) continue;
        BoardRect r = board_bounds_of(node);
        bounds.x = MIN(bounds.x,r.x);
        bounds.y = MIN(bounds.y,r.y);
        bounds.right = MAX(bounds.right,r.right);
        bounds.bottom = MAX(bounds.bottom,r.bottom);
    }
    if (bounds.right < bounds.x) return;
    double w = MAX(64,gtk_widget_get_width(b->area)-64);
    double h = MAX(64,gtk_widget_get_height(b->area)-172);
    b->z = CLAMP(MIN(w/MAX(1.,bounds.right-bounds.x),h/MAX(1.,bounds.bottom-bounds.y)),.001,1.6);
    b->x = (w/2+32)/b->z-(bounds.right+bounds.x)/2;
    b->y = (h/2+80)/b->z-(bounds.bottom+bounds.y)/2;
    board_redraw(b);
    gtk_popover_popdown(GTK_POPOVER(gtk_widget_get_ancestor(button,GTK_TYPE_POPOVER)));
}
static void collection_show(W *popover, Board *b) {
    g_autoptr(GHashTable) paths = g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
    for (size_t j=0; j<len(b->nodes); ++j) {
        const char *group = str(at(b->nodes,j),"prismCollection");
        if (!group || !*group || strlen(group)>1024) continue;
        S(copy) = g_strdup(group);
        while (*copy) {
            int count = GPOINTER_TO_INT(g_hash_table_lookup(paths,copy));
            g_hash_table_replace(paths,g_strdup(copy),GINT_TO_POINTER(count+1));
            char *slash = strrchr(copy,'/');
            if (!slash) break;
            *slash = 0;
        }
    }
    W *list = box(1,3);
    APP(list,cl(pad(label("Collections"),8),"section"));
    if (!g_hash_table_size(paths)) APP(list,pad(label("Use ••• on a card to set Course/Week"),8));
    g_autoptr(GList) keys = g_list_sort(g_hash_table_get_keys(paths),(GCompareFunc)g_strcmp0);
    for (GList *item=keys; item; item=item->next) {
        const char *path=item->data;
        int depth=0;
        for (const char *s=path; *s; ++s) depth += *s=='/';
        const char *name = strrchr(path,'/');
        S(title) = F("%s   ·   %d",name ? name+1 : path,GPOINTER_TO_INT(g_hash_table_lookup(paths,path)));
        W *item_button=btn(list,NULL,title,collection_focus,b);
        gtk_widget_set_tooltip_text(item_button,path);
        gtk_widget_set_margin_start(item_button,MIN(depth,6)*14);
        g_object_set_data_full(G_OBJECT(item_button),"group",g_strdup(path),g_free);
        W *text=CHILD(item_button);
        if (GTK_IS_LABEL(text)) {
            gtk_label_set_xalign(GTK_LABEL(text),0);
            gtk_label_set_ellipsize(GTK_LABEL(text),PANGO_ELLIPSIZE_END);
        }
    }
    W *pane=scroll(list);
    gtk_widget_set_size_request(pane,272,CLAMP(62+40*(int)g_hash_table_size(paths),110,360));
    gtk_popover_set_child(GTK_POPOVER(popover),pane);
}
static void collection_button(W *row, Board *b) {
    W *button = gtk_menu_button_new(), *popover = gtk_popover_new();
    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(button),"folder-symbolic");
    gtk_widget_set_tooltip_text(button,"Browse collections and focus a group");
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(button),popover);
    ON(popover,"show",collection_show,b);
    APP(row,button);
}
