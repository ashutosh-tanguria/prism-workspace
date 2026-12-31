static const char *page_keys[]={"pageWidth","pageHeight","inset"};
static void page_size_apply(W *w,Studio *s) {
    double v[3];
    for (int i=0;i<3;i++) {
        GtkSpinButton *spin=g_object_get_data(G_OBJECT(w),page_keys[i]);
        gtk_spin_button_update(spin);
        v[i]=gtk_spin_button_get_value(spin);
    }
    if (2*v[2]>MIN(v[0],v[1])-144) {
        gtk_label_set_text(g_object_get_data(G_OBJECT(w),"error"),"Leave at least 144 points for content");
        return;
    }
    remember_state(s);
    gboolean all=gtk_check_button_get_active(g_object_get_data(G_OBJECT(w),"all"));
    for (size_t i=0;i<len(s->pages);i++) {
        if (!all && (int)i!=s->index) continue;
        for (int j=0;j<3;j++) setj(at(s->pages,i),page_keys[j],jd(v[j]));
    }
    s->part=0;
    studio_load(s);
    studio_save(s);
    dismiss(w);
}
static void page_size_dialog(W *w,Studio *s) {
    W *body=dialog(s->d->s,"Page size in points",380,300);
    W *actions=box(0,4);
    W *save=btn(actions,NULL,"Apply",page_size_apply,s);
    for (int i=0;i<3;i++) {
        W *row=box(0,8);
        APP(body,row);
        APP(row,gtk_label_new(i==0?"Width":i==1?"Height":"Uniform margin"));
        W *spin=gtk_spin_button_new_with_range(i==2?0:180,i==2?728:1600,i==2?.05:1);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(spin),i==2?page_inset(s->root,s->p):page_dimension(s->root,s->p,i));
        APP(row,spin);
        g_object_set_data(G_OBJECT(save),page_keys[i],spin);
    }
    W *all=gtk_check_button_new_with_label("Apply to all pages");
    APP(body,all);
    g_object_set_data(G_OBJECT(save),"all",all);
    W *error=gtk_label_new("");
    APP(body,error);
    g_object_set_data(G_OBJECT(save),"error",error);
    APP(body,actions);
}
