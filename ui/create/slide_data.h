// Keep the same tab-separated matrix for native and imported tables.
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
            if (n!=2 || !*cells[0] || !*cells[1]) return FALSE;
            char *end;
            double v=g_ascii_strtod(cells[1],&end);
            if (*end || !isfinite(v) || fabs(v)>1e100) return FALSE;
        }
    }
    return TRUE;
}
static gboolean slide_bars(cairo_t *c,J *p,J *l) {
    int rows,cols;
    if (!slide_matrix(str(l,"text"),TRUE,&rows,&cols)) return FALSE;
    g_auto(GStrv) cells=g_strsplit_set(str(l,"text"),"\t\n",-1);
    double low=0, high=0, values[64];
    for (int i=0;i<rows;i++) {
        values[i]=g_ascii_strtod(cells[i*2+1],NULL);
        low=MIN(low,values[i]); high=MAX(high,values[i]);
    }
    double w=val(l,"w"), h=val(l,"h"), step=w/rows, plot=h*.72;
    double unit=plot/(high>low ? high-low : 1);
    if (!isfinite(unit)) return FALSE;
    cairo_translate(c,val(l,"x"),val(l,"y"));
    cairo_rectangle(c,0,0,w,h);
    cairo_clip(c);
    color(c,"#FFFFFF"); cairo_paint(c);
    double zero=high*unit;
    for (int i=0;i<rows;i++) {
        double x=i*step;
        color(c,values[i]<0 ? "#BE5247" : "#295684");
        cairo_rectangle(c,x+step*.14,zero,step*.72,-values[i]*unit);
        cairo_fill(c);
        slide_label(c,p,l,cells[2*i],x,plot,step,h*.14,FALSE);
        slide_label(c,p,l,cells[2*i+1],x,plot+h*.14,step,h*.14,FALSE);
    }
    color(c,"#778899");
    cairo_move_to(c,0,zero); cairo_line_to(c,w,zero); cairo_stroke(c);
    return TRUE;
}
