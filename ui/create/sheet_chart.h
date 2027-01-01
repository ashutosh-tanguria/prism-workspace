// The first column supplies shared labels. Older charts have one numeric column.
static void chart_paint(cairo_t *c, J *pages, J *p, int w, int h, int paper) {
    J *chart = field(p,"chart");
    if (!chart || w < 100 || h < 90) return;
    int col = integer(chart,"col"), start = integer(chart,"row"), n = integer(chart,"count");
    if (n < 1 || n > 256) return;
    g_auto(SheetBatch) batch = {.remaining = 262144, .pages = pages};
    int series=CLAMP(integer(chart,"series"),1,6);
    const char *palette[]={tones[paper],"#219D91","#D4893F","#567BE0","#A8589A","#76A444"};
    double values[6][256], lo = 0, hi = 0;
    color(c, inks[paper]);
    for (int j=0;j<series;j++) for (int i = 0; i < n; i++) {
        S(number) = sheet_value(&batch,p,col+1+j,start+i);
        if (!cell_numeric(p,col+1+j,start+i,number,&values[j][i])) {
            char key[12]; sheet_key(key,col+1+j,start+i);
            S(hint) = F("Chart needs a numeric value in %s", key);
            typeset(c,hint,0,13,16,12,w-32,FALSE);
            return;
        }
        lo = MIN(lo,values[j][i]); hi = MAX(hi,values[j][i]);
    }
    double scale = MAX(fabs(lo),fabs(hi));
    if (!scale) scale = 1;
    double range = hi/scale-lo/scale;
    if (!range) range = 1;
    double height = h-68, base = 30+height*(hi/scale)/range, step = (w-84.)/n;
    char a[12], b[12];
    sheet_key(a,col,start); sheet_key(b,col+series,start+n-1);
    S(title) = F("%s   ·   %s – %s",str(p,"body"),a,b);
    typeset(c,title,0,13,12,4,MAX(20,w-24-series*42),TRUE);
    for (int j=0;j<series;j++) {
        char key[12]; sheet_key(key,col+j+1,0);
        key[strcspn(key,"0123456789")]=0;
        color(c,palette[j]);
        typeset(c,key,0,12,w-(series-j)*42,5,40,TRUE);
    }
    color(c,inks[paper]);
    int kind = integer(chart,"plot");
    if (kind == 1 || kind == 2) {
        if (lo < 0 || hi <= 0) {
            typeset(c,"Use nonnegative values with a positive total",0,13,16,42,w-32,FALSE);
            return;
        }
        // Normalize before summing so a series of large numbers cannot overflow.
        double sum = 0, angle = -G_PI_2;
        for (int i=0;i<n;i++) sum += values[0][i]/hi;
        double radius = MIN((h-42.)/2,w*.23), cx = w*.26, cy = (h+26.)/2;
        int shown = MAX(1,(h-36)/18);
        for (int i=0;i<n;i++) {
            double share = values[0][i]/hi/sum, next = angle+share*2*G_PI;
            color(c,palette[i%6]);
            if (share>0) {
                cairo_new_path(c);
                cairo_arc(c,cx,cy,radius,angle,next);
                if (kind==2) cairo_arc_negative(c,cx,cy,radius*.57,next,angle);
                else cairo_line_to(c,cx,cy);
                cairo_close_path(c);
                cairo_fill(c);
            }
            angle = next;
            if (i>=shown) continue;
            double y = 30+i*18;
            if (i==shown-1 && n>shown) {
                S(more) = F("+%d more",n-i);
                color(c,inks[paper]);
                typeset(c,more,0,10,w*.53,y,w*.45,FALSE);
                continue;
            }
            cairo_rectangle(c,w*.53,y+3,9,9); cairo_fill(c);
            S(category) = sheet_value(&batch,p,col,start+i);
            S(label) = F("%.1f%%   %s",share*100,category);
            color(c,inks[paper]);
            cairo_save(c);
            cairo_rectangle(c,w*.53+14,y,w*.46-14,17); cairo_clip(c);
            typeset(c,label,0,10,w*.53+14,y,w*.46-14,FALSE);
            cairo_restore(c);
        }
        return;
    }
    if (kind == 3) {
        double row = (h-38.)/n, width = w-100., zero = 86-width*(lo/scale)/range;
        int stride = MAX(1,(int)ceil(15/row));
        cairo_set_line_width(c,1);
        cairo_move_to(c,zero,29); cairo_line_to(c,zero,h-8); cairo_stroke(c);
        for (int i=0;i<n;i++) {
            if (!(i%stride)) {
                S(category) = sheet_value(&batch,p,col,start+i);
                color(c,inks[paper]);
                cairo_save(c);
                cairo_rectangle(c,4,30+i*row,78,15); cairo_clip(c);
                typeset(c,category,0,10,4,30+i*row,78,FALSE);
                cairo_restore(c);
            }
            for (int j=0;j<series;j++) {
                color(c,palette[j]);
                cairo_rectangle(c,zero,30+(i+.1+.8*j/series)*row,width*(values[j][i]/scale)/range,.8*row/series);
                cairo_fill(c);
            }
        }
        return;
    }
    for (int j = 0; j <= 4; j++) {
        double y = 30+height*j/4;
        S(t) = g_strdup_printf("%.4g", hi*(1-j/4.)+lo*j/4.);
        typeset(c,t,0,10,4,y-6,58,FALSE);
        cairo_set_source_rgba(c,.52,.51,.58,.4);
        cairo_move_to(c,64,y); cairo_line_to(c,w-16,y); cairo_stroke(c);
        color(c,inks[paper]);
    }
    double last[6]={0};
    for (int i = 0; i < n; i++) {
        double x = 64+step*(i+.5);
        for (int j=0;j<series;j++) {
            double y=base-height*(values[j][i]/scale)/range;
            color(c,palette[j]);
            if (integer(chart,"line")) {
                cairo_set_line_width(c,2);
                if (i) { cairo_move_to(c,x-step,last[j]); cairo_line_to(c,x,y); cairo_stroke(c); }
                cairo_arc(c,x,y,2.5,0,2*G_PI);
            } else cairo_rectangle(c,x-step*.36+j*step*.72/series,base,step*.72/series,y-base);
            cairo_fill(c);
            last[j]=y;
        }
        color(c,inks[paper]);
        int stride = MAX(1,(int)ceil(65/step));
        if (i % stride == 0) {
            S(label_text) = sheet_value(&batch,p,col,start+i);
            color(c,inks[paper]);
            cairo_save(c);
            cairo_rectangle(c,x-22,h-30,60,25); cairo_clip(c);
            typeset(c,label_text,0,10,x-22,h-28,60,FALSE);
            cairo_restore(c);
        }
    }
}
static void chart_preview(GtkDrawingArea *area, cairo_t *c, int w, int h, gpointer data) {
    Studio *s = data;
    int paper = integer(s->p,"paper");
    color(c,fills[paper]); cairo_paint(c);
    chart_paint(c,s->pages,s->p,w,h,paper);
}
