static void slide_set_weights(J *l,const char *key,int n) {
    if (len(field(l,key))==(size_t)n) return;
    J *weights=json_object_new_array();
    for (int i=0;i<n;i++) push(weights,jd(1));
    setj(l,key,weights);
}
static void save_slide_data(W *w,Studio *s) {
    W *input=g_object_get_data(G_OBJECT(w),"editor");
    W *header=g_object_get_data(G_OBJECT(w),"header");
    W *error=g_object_get_data(G_OBJECT(w),"error");
    gboolean chart=!header;
    S(text)=body_text(input);
    gsize length=strlen(text);
    while (length && text[length-1]=='\n') text[--length]=0;
    int rows,cols;
    if (!slide_matrix(text,chart,&rows,&cols)) {
        gtk_label_set_text(GTK_LABEL(error),chart ? "Use label, Tab, number on every row" : "Use equal columns, 1–24, and 1–64 rows (4 KiB max)");
        return;
    }
    J *layers=field(s->p,"layers");
    gboolean edit=g_object_get_data(G_OBJECT(w),"edit")!=NULL;
    if (!edit && len(layers)>=64) {
        gtk_label_set_text(GTK_LABEL(error),"Slide object limit reached");
        return;
    }
    remember_state(s);
    J *l=edit ? at(layers,s->selected) : json_object_new_object();
    if (!edit) {
        setj(l,"type",jd(2)); setj(l,"x",jd(48)); setj(l,"y",jd(96));
        setj(l,"w",jd(440)); setj(l,"h",jd(chart ? 240 : MIN(360,rows*40)));
        setj(l,"size",jd(14)); setj(l,"ink",js("#15253E"));
        push(layers,l);
        s->selected=len(layers)-1;
    }
    setj(l,"text",js(text));
    if (chart) {
        setj(l,"barChart",jd(1));
        W *kind_w=g_object_get_data(G_OBJECT(w),"chart-kind");
        if (kind_w) setj(l,"chartKind",jd((double)gtk_drop_down_get_selected(GTK_DROP_DOWN(kind_w))));
        setj(l,"align",jd(1));
    } else {
        slide_set_weights(l,"tableRows",rows);
        slide_set_weights(l,"tableCols",cols);
        setj(l,"headerRow",jd(gtk_check_button_get_active(GTK_CHECK_BUTTON(header))));
    }
    slide_sync_controls(s);
    studio_save(s);
    dismiss(w);
}
static void slide_data_editor(W *w,Studio *s) {
    gboolean chart=EQ(gtk_widget_get_tooltip_text(w),"Chart");
    J *l=slide_selected(s);
    gboolean edit=l && (chart ? integer(l,"barChart") : field(l,"tableCols")!=NULL);
    W *body=dialog(s->d->s,chart ? "Slide chart" : "Slide table",510,410);
    APP(body,gtk_label_new(chart ? "Label, Tab, then 1–6 numbers per row (multi-series)" : "Tab for next column, Enter for next row"));
    W *kind_w=NULL;
    if (chart) {
        kind_w=gtk_drop_down_new_from_strings((const char *[]){"Column chart","Horizontal bar chart","Line chart","Pie chart",NULL});
        gtk_drop_down_set_selected(GTK_DROP_DOWN(kind_w),edit ? (guint)CLAMP(integer(l,"chartKind"),0,3) : 0);
        APP(body,kind_w);
    }
    W *input=gtk_text_view_new();
    gtk_text_view_set_accepts_tab(GTK_TEXT_VIEW(input),TRUE);
    gtk_widget_set_vexpand(input,TRUE);
    APP(body,grow(scroll(input)));
    if (edit) gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(input)),str(l,"text"),-1);
    W *header=NULL;
    if (!chart) {
        header=gtk_check_button_new_with_label("First row is a heading");
        gtk_check_button_set_active(GTK_CHECK_BUTTON(header),!edit || integer(l,"headerRow"));
        APP(body,header);
    }
    W *error=gtk_label_new("");
    APP(body,error);
    W *apply=btn(body,NULL,edit ? "Update selected" : "Insert",save_slide_data,s);
    g_object_set_data(G_OBJECT(apply),"editor",input);
    g_object_set_data(G_OBJECT(apply),"header",header);
    g_object_set_data(G_OBJECT(apply),"chart-kind",kind_w);
    g_object_set_data(G_OBJECT(apply),"error",error);
    g_object_set_data(G_OBJECT(apply),"edit",GINT_TO_POINTER(edit));
    gtk_widget_grab_focus(input);
}

static const char *vector_names[]={"Straight line","Elbow","Curve","roundRect","triangle","rtTriangle","diamond","parallelogram","trapezoid","pentagon","hexagon","octagon","star5","plus","can","document","rightArrow","leftArrow","upArrow","downArrow","chevron","homePlate","ellipse","rect",NULL};
static const char *vector_flags[]={"arrowStart","arrow","flipH","flipV"};
static void save_vector(W *w,Studio *s) {
    J *layers=field(s->p,"layers");
    gboolean edit=g_object_get_data(G_OBJECT(w),"edit")!=NULL;
    J *l=edit ? at(layers,s->selected) : NULL;
    guint choice=gtk_drop_down_get_selected(g_object_get_data(G_OBJECT(w),"kind"));
    if (choice>=G_N_ELEMENTS(vector_names)-1) return;
    if (edit && choice<3 && *str(l,"text")) {
        msg(s->d->s,"Clear shape text before converting to a line");
        dismiss(w);
        return;
    }
    remember_state(s);
    if (!edit) {
        l=json_object_new_object();
        setj(l,"text",js(""));
        setj(l,"x",jd(60)); setj(l,"y",jd(110));
        setj(l,"w",jd(180)); setj(l,"h",jd(100));
        push(layers,l);
        s->selected=len(layers)-1;
    }
    setj(l,"type",jd(choice<3 ? 5 : 6));
    if (choice>=3) setj(l,"shape",js(vector_names[choice]));
    else setj(l,"route",jd(choice));
    for (int i=0;i<4;i++)
        setj(l,vector_flags[i],jd(gtk_check_button_get_active(g_object_get_data(G_OBJECT(w),vector_flags[i]))));
    setj(l,"strokeWidth",jd(gtk_spin_button_get_value(g_object_get_data(G_OBJECT(w),"width"))));
    for (int i=0;i<2;i++) {
        const char *key=i?"fill":"stroke";
        GdkRGBA c;
        gtk_color_chooser_get_rgba(g_object_get_data(G_OBJECT(w),key),&c);
        S(hex)=F("#%02X%02X%02X",(unsigned)round(c.red*255),(unsigned)round(c.green*255),(unsigned)round(c.blue*255));
        setj(l,key,js(hex));
    }
    slide_sync_controls(s);
    studio_save(s);
    dismiss(w);
}
static void vector_editor(W *w,Studio *s) {
    J *layers=field(s->p,"layers");
    J *l=s->selected<0?NULL:at(layers,s->selected);
    gboolean edit=l && (integer(l,"type")==5 || integer(l,"type")==6);
    if ((!edit && len(layers)>=64) || (edit && integer(l,"locked"))) {
        msg(s->d->s,edit?"Unlock this object first":"Object limit reached");
        return;
    }
    W *body=dialog(s->d->s,"Shape and line",360,420);
    W *kind=gtk_drop_down_new_from_strings(vector_names);
    APP(body,kind);
    guint index=3;
    if (edit && integer(l,"type")==5) index=integer(l,"route");
    else if (edit) for (int i=3;vector_names[i];i++) if (EQ(vector_names[i],str(l,"shape"))) index=i;
    gtk_drop_down_set_selected(GTK_DROP_DOWN(kind),index);
    W *actions=box(0,4);
    W *save=btn(actions,NULL,edit?"Update selected":"Insert",save_vector,s);
    g_object_set_data(G_OBJECT(save),"edit",GINT_TO_POINTER(edit));
    g_object_set_data(G_OBJECT(save),"kind",kind);
    W *row=box(0,4);
    APP(body,row);
    for (int i=0;i<2;i++) {
        const char *key=i?"fill":"stroke";
        GdkRGBA c;
        const char *fallback=i?"#BAD3FF":"#295684";
        gdk_rgba_parse(&c,edit?slide_color(l,key,fallback):fallback);
        W *picker=gtk_color_button_new_with_rgba(&c);
        gtk_color_chooser_set_use_alpha(GTK_COLOR_CHOOSER(picker),FALSE);
        APP(row,gtk_label_new(i?"Fill":"Stroke")); APP(row,picker);
        g_object_set_data(G_OBJECT(save),key,picker);
    }
    W *width=gtk_spin_button_new_with_range(.1,64,.1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(width),edit && field(l,"strokeWidth")?val(l,"strokeWidth"):2);
    APP(row,width);
    g_object_set_data(G_OBJECT(save),"width",width);
    const char *labels[]={"Start arrow","End arrow","Reverse X","Reverse Y"};
    APP(body,gtk_label_new("Line options"));
    for (int i=0;i<4;i++) {
        W *toggle=gtk_check_button_new_with_label(labels[i]);
        gtk_check_button_set_active(GTK_CHECK_BUTTON(toggle),edit && integer(l,vector_flags[i]));
        APP(body,toggle);
        g_object_set_data(G_OBJECT(save),vector_flags[i],toggle);
    }
    APP(body,actions);
}
