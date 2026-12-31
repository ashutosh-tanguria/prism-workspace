// Rewrite qualified names and sparse coordinates on a private workbook copy.
// Refuse destructive changes to referenced cells or unrecognised expressions.
typedef struct {
    int sheet, position, delta;
    gboolean row;
    const char *rename;
} SheetChange;

static char *rewrite_refs(J *pages, int current, const char *raw, SheetChange change) {
    g_autoptr(GString) out = g_string_new("=");
    const char *cursor = raw + 1;
    int target = current;
    gboolean range = FALSE;
    while (*cursor) {
        if (out->len > 1024) return NULL;
        if (g_ascii_isspace(*cursor)) { g_string_append_c(out,*cursor++); continue; }
        if (strchr("+-*/():,%^<=>",*cursor)) {
            range = *cursor == ':';
            g_string_append_c(out,*cursor++);
            continue;
        }
        if (!range) target = current;
        char name[512];
        const char *end = sheet_qualifier(cursor,name);
        if (end) {
            target = sheet_lookup(pages,name);
            if (target < 0) return NULL;
            if (change.rename && target == change.sheet) {
                g_string_append_c(out,39);
                for (const char *p = change.rename; *p; p++) {
                    if (*p == 39) g_string_append_c(out,39);
                    g_string_append_c(out,*p);
                }
                g_string_append(out,"'!");
            } else g_string_append_len(out,cursor,end-cursor);
            cursor = end;
        } else if (g_ascii_isdigit(*cursor) || *cursor == '.') {
            char *stop;
            g_ascii_strtod(cursor,&stop);
            if (stop == cursor) return NULL;
            g_string_append_len(out,cursor,stop-cursor);
            cursor = stop;
            continue;
        }
        const char *start = cursor;
        gboolean fixed_x = *cursor == '$';
        if (fixed_x) cursor++;
        const char *letters = cursor;
        while (g_ascii_isalpha(*cursor)) cursor++;
        if (cursor == letters) return NULL;
        if (*cursor == '(' && !end) {
            g_string_append_len(out,start,cursor-start);
            continue;
        }
        gboolean fixed_y = *cursor == '$';
        if (fixed_y) cursor++;
        while (g_ascii_isdigit(*cursor)) cursor++;
        S(token) = g_ascii_strup(start,cursor-start);
        g_strdelimit(token,"$", ' ');
        char *dst = token;
        for (char *p = token; *p; p++) if (*p != ' ') *dst++ = *p;
        *dst = 0;
        int x,y;
        if (!sheet_address(token,&x,&y)) return NULL;
        if (!change.rename && target == change.sheet) {
            int *axis = change.row ? &y : &x;
            if (*axis == change.position && change.delta < 0) return NULL;
            if (*axis >= change.position) *axis += change.delta;
            if (x >= SHEET_COLS || y >= SHEET_ROWS) return NULL;
        }
        char key[12];
        sheet_key(key,x,-1);
        g_string_append_printf(out,"%s%s%s%d",fixed_x ? "$" : "",key,fixed_y ? "$" : "",y+1);
        range = FALSE;
    }
    return out->len <= 1024 ? g_string_free(g_steal_pointer(&out),FALSE) : NULL;
}

static gboolean sheet_referenced(Studio *s) {
    for (int i = 0; i < (int)len(s->pages); i++) {
        if (i == s->index) continue;
        J *p = at(s->pages,i);
        json_object_object_foreach(field(p,"cells"),key,value) {
            const char *raw = json_object_get_string(value);
            int x,y;
            if (*raw != '=' || !strchr(raw,'!') || !sheet_address(key,&x,&y) ||
                !EQ(cell_kind(p,x,y),"formula")) continue;
            while (*raw) {
                char name[512];
                const char *next = sheet_qualifier(raw,name);
                if (next) {
                    if (sheet_lookup(s->pages,name) == s->index) return TRUE;
                    raw = next;
                } else raw++;
            }
        }
    }
    return FALSE;
}
static gboolean sheet_change(Studio *s, SheetChange change) {
    J *copy = NULL;
    if (json_object_deep_copy(s->root,&copy,NULL)) return FALSE;
    J *pages = field(copy,"pages"), *selected = at(pages,s->index);
    gsize budget = PROJECT_LIMIT;
    for (int i = 0; i < (int)len(pages); i++) {
        J *p = at(pages,i);
        json_object_object_foreach(field(p,"cells"),key,value) {
            const char *raw = json_object_get_string(value);
            int x,y;
            if (*raw != '=' || !sheet_address(key,&x,&y) || !EQ(cell_kind(p,x,y),"formula")) continue;
            if (change.rename && !strchr(raw,'!')) continue;
            S(next) = rewrite_refs(pages,i,raw,change);
            if (!next || strlen(next) > budget) goto fail;
            budget -= strlen(next);
            if (!EQ(raw,next)) setj(field(p,"cells"),key,js(next));
        }
    }
    if (change.rename) setj(selected,"body",js(change.rename));
    else {
        if (!sheet_shift(selected,change.row,change.position,change.delta)) goto fail;
        J *chart = field(selected,"chart");
        if (chart) {
            const char *axis = change.row ? "row" : "col";
            int start = integer(chart,axis);
            int size = change.row ? integer(chart,"count") : 1+MAX(1,integer(chart,"series"));
            if (change.position < start || (change.position == start && change.delta > 0))
                setj(chart,axis,json_object_new_int(start+change.delta));
            else if (change.position < start+size) {
                if (!change.row) goto fail;
                setj(chart,"count",json_object_new_int(size+change.delta));
            }
        }
        const char *key = change.row ? "frozenRows" : "frozenCols";
        int fixed = integer(selected,key);
        if (change.position < fixed) setj(selected,key,json_object_new_int(fixed+change.delta));
    }
    if (!valid_project(copy) || strlen(encode(copy)) > PROJECT_LIMIT) goto fail;
    remember_state(s);
    setj(s->root,"pages",json_object_get(pages));
    s->pages = pages;
    s->p = selected;
    json_object_put(copy);
    return TRUE;
fail:
    json_object_put(copy);
    return FALSE;
}
