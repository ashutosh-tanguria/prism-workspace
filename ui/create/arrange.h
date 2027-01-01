static gboolean in_group(J *l,J *other) {
    const char *name=str(l,"group");
    return l==other || (name && *name && EQ(name,str(other,"group")));
}
// Return 0 when every group member fits the page, 1 for a locked member, 2 for bounds.
static int group_check(Studio *s,J *l,double nx,double ny,double nw,double nh) {
    if (!(nw>=1 && nh>=1)) return 2;
    J *layers=field(s->p,"layers");
    double ox=val(l,"x"),oy=val(l,"y"),ow=val(l,"w"),oh=val(l,"h");
    if (!(ow>=1 && oh>=1)) return 2;
    double sx=nw/ow,sy=nh/oh;
    double pw=page_dimension(s->root,s->p,0),ph=page_dimension(s->root,s->p,1);
    for (size_t i=0;i<len(layers);i++) {
        J *o=at(layers,i);
        if (!in_group(l,o)) continue;
        if (integer(o,"locked")) return 1;
        double x=nx+(val(o,"x")-ox)*sx,y=ny+(val(o,"y")-oy)*sy;
        double w=val(o,"w")*sx,h=val(o,"h")*sy;
        if (!(w>=1 && h>=1) || x<0 || y<0 || x+w>pw+.001 || y+h>ph+.001) return 2;
    }
    return 0;
}
static gboolean group_transform(Studio *s,J *l,double nx,double ny,double nw,double nh) {
    if (group_check(s,l,nx,ny,nw,nh)) return FALSE;
    J *layers=field(s->p,"layers");
    double ox=val(l,"x"),oy=val(l,"y"),ow=val(l,"w"),oh=val(l,"h");
    double sx=nw/ow,sy=nh/oh;
    for (size_t i=0;i<len(layers);i++) {
        J *o=at(layers,i);
        if (!in_group(l,o)) continue;
        setj(o,"x",jd(nx+(val(o,"x")-ox)*sx));
        setj(o,"y",jd(ny+(val(o,"y")-oy)*sy));
        setj(o,"w",jd(val(o,"w")*sx));
        setj(o,"h",jd(val(o,"h")*sy));
    }
    return TRUE;
}
static gboolean group_move(Studio *s,J *l,double x,double y) {
    double pw=page_dimension(s->root,s->p,0),ph=page_dimension(s->root,s->p,1);
    return group_transform(s,l,CLAMP(x,0,MAX(0,pw-val(l,"w"))),
                           CLAMP(y,0,MAX(0,ph-val(l,"h"))),val(l,"w"),val(l,"h"));
}
static void distribute(W *w,Studio *s) {
    int op=GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w),"arrange"));
    const char *key=op%2?"y":"x", *extent=op%2?"h":"w";
    J *layers=field(s->p,"layers"), *l=s->selected<0?NULL:at(layers,s->selected);
    if (!l || !str(l,"group") || !*str(l,"group")) {
        msg(s->d->s,"Assign the same group name to two or more objects first"); return;
    }
    J *members[64];
    double left=G_MAXDOUBLE,right=-G_MAXDOUBLE,total=0;
    int n=0;
    for (size_t i=0;i<len(layers);i++) {
        J *o=at(layers,i);
        if (!in_group(l,o)) continue;
        if (integer(o,"locked")) { msg(s->d->s,"Unlock all group members first"); return; }
        double a=val(o,key),size=val(o,extent);
        left=MIN(left,a); right=MAX(right,a+size); total+=size;
        int j=n++;
        while (j>0 && val(members[j-1],key)>a) { members[j]=members[j-1]; j--; }
        members[j]=o;
    }
    if (n<2 || (op>=6 && n<3)) {msg(s->d->s,"Use two objects for alignment or three for spacing");return;}
    double gap=(right-left-total)/(n-1), next=left, pos[64];
    for (int i=0;i<n;i++) {
        double size=val(members[i],extent);
        pos[i]=op<2?left:op<4?(left+right-size)/2:op<6?right-size:next;
        next+=size+gap;
        if (pos[i]<-1200 || pos[i]>1600) { msg(s->d->s,"Group exceeds canvas limits"); return; }
    }
    remember_state(s);
    for (int i=0;i<n;i++) setj(members[i],key,jd(pos[i]));
    studio_save(s);
}
static const char *object_keys[]={"x","y","w","h","size","gridStep"};
static void save_geometry(W *w,Studio *s) {
    J *l=s->selected<0?NULL:at(field(s->p,"layers"),s->selected);
    int v[6];
    for (int i=0;i<6;i++) {
        GtkSpinButton *spin=g_object_get_data(G_OBJECT(w),object_keys[i]);
        gtk_spin_button_update(spin);
        v[i]=gtk_spin_button_get_value_as_int(spin);
    }
    gboolean editable=l && !integer(l,"locked");
    gboolean changed[5]={0};
    if (editable) for (int i=0;i<5;i++) {
        GtkSpinButton *spin=g_object_get_data(G_OBJECT(w),object_keys[i]);
        changed[i]=v[i]!=*(double*)g_object_get_data(G_OBJECT(spin),"initial");
    }
    gboolean grouped=editable && str(l,"group") && *str(l,"group");
    gboolean moved=changed[0] || changed[1] || changed[2] || changed[3];
    double nx=changed[0]?v[0]:val(l,"x"), ny=changed[1]?v[1]:val(l,"y");
    double nw=changed[2]?v[2]:val(l,"w"), nh=changed[3]?v[3]:val(l,"h");
    if (grouped && moved) {
        int issue=group_check(s,l,nx,ny,nw,nh);
        if (issue==1) { msg(s->d->s,"Unlock all group members first"); return; }
        if (issue) { msg(s->d->s,"Keep the whole group inside the page"); return; }
    }
    remember_state(s);
    if (editable) {
        W *group=g_object_get_data(G_OBJECT(w),"group");
        S(name)=g_strdup(TXT(group)); g_strstrip(name);
        if (*name) setj(l,"group",js(name)); else json_object_object_del(l,"group");
        if (grouped && moved) {
            group_transform(s,l,nx,ny,nw,nh);
            if (changed[4]) setj(l,"size",jd(v[4]));
        } else for (int i=0;i<5;i++)
            if (changed[i]) setj(l,object_keys[i],jd(v[i]));
        const char *keys[]={"bold","italic","flipH","flipV"};
        for(int i=0;i<4;i++) {
            W *toggle=g_object_get_data(G_OBJECT(w),keys[i]);
            int current=gtk_check_button_get_active(GTK_CHECK_BUTTON(toggle))?2:1;
            if (current!=GPOINTER_TO_INT(g_object_get_data(G_OBJECT(toggle),"initial")))
                setj(l,keys[i],jd(current==2));
        }
        GtkSpinButton *rot_spin=g_object_get_data(G_OBJECT(w),"rotation");
        double rot_v=gtk_spin_button_get_value(rot_spin);
        if (rot_v!=*(double*)g_object_get_data(G_OBJECT(rot_spin),"initial")) setj(l,integer(l,"type")==4?"frameRotation":"rotation",jd(rot_v));
        GtkSpinButton *op_spin=g_object_get_data(G_OBJECT(w),"opacity");
        double op_v=gtk_spin_button_get_value(op_spin);
        if (op_v!=*(double*)g_object_get_data(G_OBJECT(op_spin),"initial")) setj(l,"opacity",jd(integer(l,"type")==4?op_v:op_v/100.0));
    }
    setj(s->p,"gridStep",jd(v[5]));
    const char *colors[]={"background","ink","fill"};
    for (int i=0;i<3;i++) {
        if (i && (!l || integer(l,"locked"))) break;
        W *picker=g_object_get_data(G_OBJECT(w),colors[i]);
        if (!g_object_get_data(G_OBJECT(picker),"changed")) continue;
        GdkRGBA c;
        gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(picker),&c);
        S(hex)=F("#%02X%02X%02X",(unsigned)round(c.red*255),(unsigned)round(c.green*255),(unsigned)round(c.blue*255));
        setj(i?l:s->p,i?colors[i]:"slideBackground",js(hex));
    }
    studio_save(s);
    dismiss(w);
}
static void mark_paint(W *picker,gpointer unused) { g_object_set_data(G_OBJECT(picker),"changed",picker); }
static void geometry_dialog(W *w,Studio *s) {
    J *l=s->selected<0?NULL:at(field(s->p,"layers"),s->selected);
    W *body=dialog(s->d->s,"Page and object settings",410,520);
    W *actions=box(0,4),*save=btn(actions,NULL,"Apply",save_geometry,s);
    gboolean editable=l && !integer(l,"locked");
    W *group=entry("Group name • blank to ungroup");
    gtk_entry_set_max_length(GTK_ENTRY(group),128);
    gtk_editable_set_text(GTK_EDITABLE(group),l && str(l,"group")?str(l,"group"):"");
    APP(body,group);
    gtk_widget_set_sensitive(group,editable);
    g_object_set_data(G_OBJECT(save),"group",group);
    const char *names[]={"Left","Top","Width","Height","Text size","Ruler and snap interval • 0 off"};
    for (int i=0;i<6;i++) {
        W *row=box(0,8); APP(body,row);
        APP(row,wide(gtk_label_new(names[i])));
        W *spin=gtk_spin_button_new_with_range(i<2?-1200:i==5?0:i==4?4:1,i==5?160:i==4?180:1600,1);
        double value=i==5?integer(s->p,"gridStep"):l && field(l,object_keys[i])?val(l,object_keys[i]):16;
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(spin),round(value));
        double *initial=g_new(double,1); *initial=round(value);
        g_object_set_data_full(G_OBJECT(spin),"initial",initial,g_free);
        APP(row,spin); gtk_widget_set_sensitive(spin,i==5 || editable);
        g_object_set_data(G_OBJECT(save),object_keys[i],spin);
    }
    W *style=box(0,6); APP(body,style);
    const char *tkeys[]={"bold","italic","flipH","flipV"};
    const char *tlabels[]={"Bold","Italic","Flip H","Flip V"};
    for(int i=0;i<4;i++) {
        const char *key=tkeys[i];
        W *toggle=gtk_check_button_new_with_label(tlabels[i]);
        gboolean active=l && (field(l,key) ? integer(l,key) : i==0 && integer(l,"type")==2);
        gtk_check_button_set_active(GTK_CHECK_BUTTON(toggle),active);
        g_object_set_data(G_OBJECT(toggle),"initial",GINT_TO_POINTER(active?2:1));
        gtk_widget_set_sensitive(toggle,editable);
        g_object_set_data(G_OBJECT(save),key,toggle);
        APP(style,toggle);
    }
    const char *xnames[]={"Rotation (deg)","Opacity (%)"};
    const char *xkeys[]={"rotation","opacity"};
    for(int i=0;i<2;i++) {
        W *xrow=box(0,8); APP(body,xrow);
        APP(xrow,wide(gtk_label_new(xnames[i])));
        gboolean bitmap=l && integer(l,"type")==4;
        W *spin=gtk_spin_button_new_with_range(i && !bitmap?5:0,i?100:360,1);
        double cur=i ? (l && field(l,"opacity") ? round(val(l,"opacity")*(bitmap?1:100)) : 100)
                     : (l ? round(val(l,bitmap?"frameRotation":"rotation")) : 0);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(spin),cur);
        double *init=g_new(double,1); *init=cur;
        g_object_set_data_full(G_OBJECT(spin),"initial",init,g_free);
        APP(xrow,spin); gtk_widget_set_sensitive(spin,editable);
        g_object_set_data(G_OBJECT(save),xkeys[i],spin);
    }
    W *row=box(0,6);APP(body,row);
    const char *colors[]={"background","ink","fill"};
    int paper=integer(s->p,"paper");
    for(int i=0;i<3;i++) {
        GdkRGBA c;
        const char *fallback=i==0?fills[paper]:i==1?inks[paper]:tones[paper];
        gdk_rgba_parse(&c,!i?slide_color(s->p,"slideBackground",fallback):l?slide_color(l,colors[i],fallback):fallback);
        W *picker=gtk_color_button_new_with_rgba(&c);
        gtk_color_chooser_set_use_alpha(GTK_COLOR_CHOOSER(picker),FALSE);
        gtk_widget_set_sensitive(picker,!i || editable);
        APP(row,gtk_label_new(colors[i])); APP(row,picker);
        g_object_set_data(G_OBJECT(save),colors[i],picker);
        ON(picker,"color-set",mark_paint,NULL);
    }
    APP(body,actions);
}
static void arrange_tools(W *box_parent,Studio *s) {
    btn(box_parent,NULL,"Page and object settings",geometry_dialog,s);
    W *tools=gtk_expander_new("Align and space grouped objects");
    APP(box_parent,tools);
    W *list=box(1,2); gtk_expander_set_child(GTK_EXPANDER(tools),list);
    const char *names[]={"Left","Top","Center X","Center Y","Right","Bottom","Space X","Space Y"};
    for (int i=0;i<8;i+=2) {
        W *row=box(0,2); APP(list,row);
        for(int j=i;j<i+2;j++) {
            W *action=btn(row,NULL,names[j],distribute,s);
            g_object_set_data(G_OBJECT(action),"arrange",GINT_TO_POINTER(j));
        }
    }
}
