// Adjustment values live alongside the original pixels in the project.
static const char *adjust_keys[] = {"brightness","contrast","opacity","gray","leftCrop","rightCrop","topCrop","bottomCrop"};
static const char *adjust_labels[] = {"Brightness","Contrast","Opacity %","Grayscale %","Crop left %","Crop right %","Crop top %","Crop bottom %"};

static void apply_adjustments(W *button, Studio *s) {
    J *l = s->selected < 0 ? NULL : at(field(s->p,"layers"),s->selected);
    if (!l || integer(l,"type") != 4 || integer(l,"locked")) return;
    int v[G_N_ELEMENTS(adjust_keys)];
    for (int i=0; i<G_N_ELEMENTS(v); i++) {
        GtkSpinButton *spin = g_object_get_data(G_OBJECT(button),adjust_keys[i]);
        gtk_spin_button_update(spin);
        v[i] = gtk_spin_button_get_value_as_int(spin);
    }
    if (v[4]+v[5]>=100 || v[6]+v[7]>=100) {
        gtk_label_set_text(g_object_get_data(G_OBJECT(button),"error"),"Keep at least 1% of each dimension");
        return;
    }
    GtkDropDown *mask = g_object_get_data(G_OBJECT(button),"mask");
    remember_state(s);
    setj(l,"mask",jd(gtk_drop_down_get_selected(mask)));
    for (int i=0; i<G_N_ELEMENTS(v); i++) setj(l,adjust_keys[i],jd(v[i]));
    json_object_set_userdata(l,NULL,NULL);
    studio_save(s);
    dismiss(button);
}
static void reset_adjustments(W *button, W *apply) {
    gtk_drop_down_set_selected(g_object_get_data(G_OBJECT(apply),"mask"),0);
    for (int i=0; i<G_N_ELEMENTS(adjust_keys); i++)
        gtk_spin_button_set_value(g_object_get_data(G_OBJECT(apply),adjust_keys[i]),i==2 ? 100 : 0);
}
static void adjust_picture(W *trigger, Studio *s) {
    J *l = s->selected < 0 ? NULL : at(field(s->p,"layers"),s->selected);
    if (!l || integer(l,"type") != 4 || integer(l,"locked")) {
        msg(s->d->s,"Select an unlocked image");
        return;
    }
    W *body = dialog(s->d->s,"Adjust picture",380,540);
    W *actions = box(0,6);
    W *apply = btn(actions,NULL,"Apply",apply_adjustments,s);
    btn(actions,NULL,"Reset",reset_adjustments,apply);
    for (int i=0; i<G_N_ELEMENTS(adjust_keys); i++) {
        W *row = box(0,6);
        APP(body,row);
        APP(row,gtk_label_new(adjust_labels[i]));
        W *spin = gtk_spin_button_new_with_range(i<2 ? -100 : 0,i>=4 ? 99 : 100,1);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(spin),i==2 && !field(l,"opacity") ? 100 : integer(l,adjust_keys[i]));
        APP(row,spin);
        g_object_set_data(G_OBJECT(apply),adjust_keys[i],spin);
    }
    const char *masks[] = {"No mask","Ellipse","Diamond","Rounded corners",NULL};
    W *mask = gtk_drop_down_new_from_strings(masks);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(mask),integer(l,"mask"));
    gtk_widget_set_tooltip_text(mask,"Clip the cropped picture without changing the source");
    g_object_set_data(G_OBJECT(apply),"mask",mask);
    APP(body,mask);
    W *error = gtk_label_new("");
    APP(body,error);
    g_object_set_data(G_OBJECT(apply),"error",error);
    APP(body,actions);
}
static void toggle_layer_lock(W *button, Studio *s) {
    J *l = s->selected < 0 ? NULL : at(field(s->p,"layers"),s->selected);
    if (!l) { msg(s->d->s,"Select an object"); return; }
    remember_state(s);
    setj(l,"locked",jd(!integer(l,"locked")));
    studio_save(s);
    msg(s->d->s,integer(l,"locked") ? "Object locked" : "Object unlocked");
}
