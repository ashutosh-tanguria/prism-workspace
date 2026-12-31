// Keep the same tab-separated matrix for native and imported tables and charts.
static gboolean slide_matrix(const char *text, gboolean chart, int *rows, int *cols) {
    if (!text || !*text || strlen(text)>4096) return FALSE;
    g_auto(GStrv) lines = g_strsplit(text,"\n",-1);
    *rows = g_strv_length(lines);
    if (*rows>64) return FALSE;
    for (int i=0;i<*rows;i++) {
        g_auto(GStrv) cells = g_strsplit(lines[i],"\t",-1);
        int n = g_strv_length(cells);
        if (n<1 || n>24 || (i && n!=*cols)) return FALSE;
        *cols=n;
        if (chart) {
            if (n<2 || n>7 || !*cells[0]) return FALSE;
            for (int c=1;c<n;c++) {
                if (!*cells[c]) return FALSE;
                char *end;
                double v=g_ascii_strtod(cells[c],&end);
                if (*end || !isfinite(v) || fabs(v)>1e100) return FALSE;
            }
        }
    }
    return TRUE;
}
static const char *chart_palette[6]={"#295684","#D96B43","#3B8A6A","#7A5EA8","#C7942A","#BE5247"};
static gboolean slide_bars(cairo_t *c,J *p,J *l) {
    int rows,cols;
    if (!slide_matrix(str(l,"text"),TRUE,&rows,&cols)) return FALSE;
    int series = cols - 1;
    g_auto(GStrv) lines=g_strsplit(str(l,"text"),"\n",-1);
    double values[64][6];
    char *labels[64];
    double low=0, high=0, total=0;
    for (int i=0;i<rows;i++) {
        g_auto(GStrv) cells=g_strsplit(lines[i],"\t",-1);
        labels[i]=g_strdup(cells[0]);
        for (int s=0;s<series;s++) {
            double v=g_ascii_strtod(cells[1+s],NULL);
            values[i][s]=v;
            low=MIN(low,v); high=MAX(high,v);
            if (s==0 && v>0) total+=v;
        }
    }
    int kind = integer(l,"chartKind"); // 0=col, 1=bar, 2=line, 3=pie
    double w=val(l,"w"), h=val(l,"h");
    cairo_translate(c,val(l,"x"),val(l,"y"));
    cairo_rectangle(c,0,0,w,h);
    cairo_clip(c);
    color(c,"#FFFFFF"); cairo_paint(c);
    if (kind==3 && total>0) {
        double cx=w*.38, cy=h*.5, r=MIN(w*.34,h*.42), angle=-G_PI/2;
        for (int i=0;i<rows;i++) {
            double v=MAX(0,values[i][0]);
            double sweep=2*G_PI*(v/total);
            color(c,chart_palette[i%6]);
            cairo_move_to(c,cx,cy);
            cairo_arc(c,cx,cy,r,angle,angle+sweep);
            cairo_close_path(c);
            cairo_fill(c);
            angle+=sweep;
            double ly=12+i*MIN(20.,(h-20)/MAX(1,rows));
            cairo_rectangle(c,w*.72,ly,10,10); cairo_fill(c);
            S(cap)=F("%s (%.1f%%)",labels[i],100*v/total);
            slide_label(c,p,l,cap,w*.72+14,ly-2,w*.26-14,16,FALSE);
        }
    } else if (kind==1) {
        double plot=w*.62, row_h=h/rows, unit=plot/(high>low?high-low:1);
        double zero=w*.26-low*unit;
        for (int i=0;i<rows;i++) {
            double y0=i*row_h;
            slide_label(c,p,l,labels[i],4,y0,w*.24,row_h,FALSE);
            double bar_h=(row_h*.76)/series;
            for (int s=0;s<series;s++) {
                double v=values[i][s];
                color(c,series==1 && v<0?"#BE5247":chart_palette[s%6]);
                cairo_rectangle(c,zero,y0+row_h*.12+s*bar_h,v*unit,bar_h*.9);
                cairo_fill(c);
            }
        }
        color(c,"#778899");
        cairo_move_to(c,zero,0); cairo_line_to(c,zero,h); cairo_stroke(c);
    } else if (kind==2) {
        double plot=h*.74, step=w/MAX(1,rows), unit=plot/(high>low?high-low:1);
        double zero=high*unit+4;
        color(c,"#CBD5E1"); cairo_set_line_width(c,1);
        cairo_move_to(c,0,zero); cairo_line_to(c,w,zero); cairo_stroke(c);
        for (int s=0;s<series;s++) {
            color(c,chart_palette[s%6]);
            cairo_set_line_width(c,2.2);
            for (int i=0;i<rows;i++) {
                double px=i*step+step/2, py=zero-values[i][s]*unit;
                if (!i) cairo_move_to(c,px,py); else cairo_line_to(c,px,py);
            }
            cairo_stroke(c);
            for (int i=0;i<rows;i++) {
                double px=i*step+step/2, py=zero-values[i][s]*unit;
                cairo_arc(c,px,py,3,0,2*G_PI); cairo_fill(c);
            }
        }
        for (int i=0;i<rows;i++) slide_label(c,p,l,labels[i],i*step,h*.78,step,h*.2,FALSE);
    } else {
        double step=w/rows, plot=h*.72, unit=plot/(high>low?high-low:1);
        if (!isfinite(unit)) { for (int i=0;i<rows;i++) g_free(labels[i]); return FALSE; }
        double zero=high*unit;
        for (int i=0;i<rows;i++) {
            double x=i*step, bw=(step*.78)/series;
            for (int s=0;s<series;s++) {
                double v=values[i][s];
                color(c,series==1 && v<0?"#BE5247":chart_palette[s%6]);
                cairo_rectangle(c,x+step*.11+s*bw,zero,bw*.92,-v*unit);
                cairo_fill(c);
            }
            slide_label(c,p,l,labels[i],x,plot,step,h*.14,FALSE);
            S(first)=F("%.4g",values[i][0]);
            slide_label(c,p,l,first,x,plot+h*.14,step,h*.14,FALSE);
        }
        color(c,"#778899");
        cairo_move_to(c,0,zero); cairo_line_to(c,w,zero); cairo_stroke(c);
    }
    for (int i=0;i<rows;i++) g_free(labels[i]);
    return TRUE;
}
