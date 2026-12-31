static const char *themes[] = {
    "Burgundy Noir", "Amethyst Smoke", "Espresso Glass", "Graphite Frost",  "Obsidian",
    "Ivory Mist",    "Lavender Pearl", "Moss & Stone",   "System Adaptive", NULL};
typedef struct {
    char *base, *tint, *glow, *ink, *accent;
    gboolean dark;
} Palette;
static Palette colors[] = {{"#190f16", "#34202b", "#7e304b", "#f4ebe8", "#f2ac9f", 1},
                           {"#171421", "#322b43", "#674d90", "#f1eafa", "#c8aff6", 1},
                           {"#1d1410", "#3b2b23", "#864b29", "#faefdf", "#efba84", 1},
                           {"#16171a", "#2c3035", "#454c56", "#f0f2f5", "#c8d2de", 1},
                           {"#060607", "#101012", "#141417", "#fafafa", "#e4e4ed", 1},
                           {"#fbf7f1", "#f4e8dc", "#edbfb4", "#39222a", "#933b54", 0},
                           {"#f8f7fc", "#ebe8f4", "#cebfe9", "#302945", "#675394", 0},
                           {"#171c18", "#2c352c", "#51614c", "#f0efdf", "#c8d5a3", 1}};
static Palette active;
static gboolean system_dark(void) {
    GSettingsSchemaSource *source = g_settings_schema_source_get_default();
    g_autoptr(GSettingsSchema) schema =
        source ? g_settings_schema_source_lookup(source, "org.gnome.desktop.interface", TRUE) : NULL;
    if (schema && g_settings_schema_has_key(schema, "color-scheme")) {
        g_autoptr(GSettings) s = g_settings_new_full(schema, NULL, NULL);
        S(v) = g_settings_get_string(s, "color-scheme");
        return EQ(v, "prefer-dark");
    }
    return FALSE;
}
static gboolean composite(void) {
    GdkDisplay *d = gdk_display_get_default();
    return gdk_display_is_composited(d) && gdk_display_is_rgba(d);
}
static void style(void) {
    int i = CLAMP(pref("material-theme", 0), 0, 8);
    if (i == 8)
        i = system_dark() ? 0 : 5;
    active = colors[i];
    Palette p = active;
    int mode = pref("glass-mode", 0);
    gboolean native = mode == 1 && composite(), solid = mode == 3 || pref("contrast", 0);
    GtkSettings *settings = gtk_settings_get_default();
    g_object_set(settings, "gtk-application-prefer-dark-theme", p.dark, NULL);
    // An app preference can reduce motion further, never override the desktop's opt-out.
    if (pref("motion", 1))
        gtk_settings_reset_property(settings, "gtk-enable-animations");
    else
        g_object_set(settings, "gtk-enable-animations", FALSE, NULL);
    S(accent) = get("custom-accent", p.accent);
    S(tint) = get("custom-tint", p.tint);
    GdkRGBA c;
    if (!gdk_rgba_parse(&c, accent)) {
        g_free(accent);
        accent = g_strdup(p.accent);
    }
    if (!gdk_rgba_parse(&c, tint)) {
        g_free(tint);
        tint = g_strdup(p.tint);
    }
    int radius = pref("radius", 10), font = pref("font", 10);
    GString *sheet = g_string_new("");
    g_string_append_printf(sheet,
                           "@define-color base %s;@define-color tint %s;@define-color glow "
                           "%s;@define-color accent %s;@define-color ink %s;@define-color mist %s;",
                           p.base, tint, p.glow, accent, p.ink, p.dark ? "#ffefeb" : "#643f57");
    g_string_append_len(sheet, (char *)prism_css, prism_css_len);
    g_string_append_printf(
        sheet,
        "window.prism,window.sheet {font-size:%dpt;font-family:\"%s\",sans-serif;} .prism "
        "button,.sheet button,.prism entry,.sheet entry {border-radius:%dpx;transition-duration:%dms;} "
        ".prism image { -gtk-icon-size:%dpx; }",
        font, pref("font-choice", 0) ? "DejaVu Sans" : "Ubuntu Sans", radius,
        pref("motion", 1) ? pref("speed", 160) : 0, pref("icons", 16));
#define opacity(k, v) (solid ? 1.0 : pref(k, v) * .01)
    char a[32], b[32], h[32], t[32], e[32], sh[32], br[32];
#define dec(buf, n) g_ascii_formatd(buf, sizeof buf, "%.2f", n)
    g_string_append_printf(
        sheet,
        "window.prism {background-color:alpha(@base,%s);} .prism .side "
        "{background-color:alpha(@base,%s);} .prism .bar {background-color:alpha(@tint,%s);} .prism "
        "notebook>header tab:checked {background-color:alpha(@mist,%s);} .prism .glass "
        "{border-color:alpha(@mist,%s);box-shadow:0 4px 14px alpha(black,%s);border-radius:%dpx;} "
        ".prism .nav {min-height:%dpx;}",
        dec(a, native ? opacity("opacity", 82) : 1.), dec(b, opacity("side-alpha", 24)),
        dec(h, opacity("toolbar-alpha", 45)), dec(t, solid ? .18 : opacity("tabs-alpha", 11)),
        dec(e, opacity("edge", 16)), dec(sh, pref("shadow", 10) * .01), radius + 3,
        pref("compact", 0) ? 19 : 25);
    if (solid)
        g_string_append(sheet, "window.prism,.prism .side {background-image:none;} .prism "
                               ".muted,.prism .mini{color:@ink;}");
    else if (!native)
        g_string_append_printf(sheet,
                               "window.prism{background-image:radial-gradient(ellipse at 62%% "
                               "15%%,alpha(@glow,%s),alpha(@glow,0) 63%%),radial-gradient(ellipse at "
                               "12%% 96%%,alpha(@glow,.27),alpha(@glow,0) "
                               "48%%),linear-gradient(125deg,alpha(@tint,.65),alpha(@tint,0) 84%%);}",
                               dec(br, pref("brightness", 48) * .01));
    S(bg) = get("reading-color", NULL);
    if (bg && gdk_rgba_parse(&c, bg)) {
        S(safe) = gdk_rgba_to_string(&c);
        g_string_append_printf(sheet, ".prism .paper,.prism.immersive .paper{background:%s;}", safe);
    }
    gtk_css_provider_load_from_string(css, sheet->str);
    g_string_free(sheet, TRUE);
    for (GList *l = gtk_application_get_windows(app); l; l = l->next) {
        Shell *s = g_object_get_data(l->data, "shell");
        if (!s)
            continue;
        if (s->stack) gtk_stack_set_transition_duration(GTK_STACK(s->stack),
            pref("motion", 1) ? CLAMP(pref("speed", 160), 0, 300) : 0);
        for (int k = 0; k < gtk_notebook_get_n_pages(GTK_NOTEBOOK(s->tabs)); k++) {
            Doc *d =
                g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(GTK_NOTEBOOK(s->tabs), k)), "doc");
            if (d->view)
                gtk_source_buffer_set_style_scheme(GTK_SOURCE_BUFFER(buffer(d)),
                                                   gtk_source_style_scheme_manager_get_scheme(
                                                       gtk_source_style_scheme_manager_get_default(),
                                                       p.dark ? "Adwaita-dark" : "Adwaita"));
            if (d->board)
                board_refresh_style(d);
        }
    }
}
static void tune(W *w, GParamSpec *p, Shell *s) {
    char *k = g_object_get_data(G_OBJECT(w), "key");
    int value = GTK_IS_SWITCH(w)      ? gtk_switch_get_active(GTK_SWITCH(w))
                : GTK_IS_DROP_DOWN(w) ? gtk_drop_down_get_selected(GTK_DROP_DOWN(w))
                                      : gtk_range_get_value(GTK_RANGE(w));
    num(k, value);
    style();
    if (EQ(k, "width"))
        gtk_paned_set_position(GTK_PANED(s->split), value);
}
static void setting(W *b, Shell *s, const char *name, const char *k, int def, int min, int max) {
    W *r = box(0, 10);
    APP(b, r);
    APP(r, wide(label(name)));
    W *w;
    if (EQ(k, "material-theme") || EQ(k, "glass-mode") || EQ(k, "startup")) {
        const char *modes[] = {"Automatic", "Native alpha", "Soft Glass", "Solid", NULL};
        const char *startup[] = {"Home", "Restore session", "Last folder", "Empty window", NULL};
        w = gtk_drop_down_new_from_strings(EQ(k, "startup")      ? startup
                                           : EQ(k, "glass-mode") ? modes
                                                                 : themes);
        gtk_drop_down_set_selected(GTK_DROP_DOWN(w), pref(k, def));
        ON(w, "notify::selected", tune, s);
    } else if (max) {
        w = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, min, max, 1);
        gtk_widget_set_size_request(w, 180, -1);
        gtk_range_set_value(GTK_RANGE(w), pref(k, def));
    } else {
        w = gtk_switch_new();
        gtk_switch_set_active(GTK_SWITCH(w), pref(k, def));
        ON(w, "notify::active", tune, s);
    }
    APP(r, w);
    g_object_set_data(G_OBJECT(w), "key", (void *)k);
}
static void scale_change(W *w, Shell *s) { tune(w, NULL, s); }
static void reset_style(W *w, Shell *s) {
    sqlite3_exec(db,
                 "DELETE FROM state WHERE k IN "
                 "('material-theme','glass-mode','edge','speed','toolbar-alpha','tabs-alpha','radius','"
                 "brightness','icons','contrast','font-choice','shadow','custom-accent','custom-tint','"
                 "opacity','side-alpha','font','width','accent','compact','motion','board-dark')",
                 NULL, NULL, NULL);
    style();
    gtk_paned_set_position(GTK_PANED(s->split), 190);
    dismiss(w);
}
static void privacy_clear(W *w, Shell *s) {
    sqlite3_exec(db,
                 "DELETE FROM state WHERE k LIKE 'recent:%' OR k LIKE 'reading:%' OR k IN "
                 "('session','closed','shelf')",
                 NULL, NULL, NULL);
    recent(s);
    msg(s, "Recent files, shelf and session cleared");
}
typedef struct {
    const char *k;
    int min, max;
} Token;
static Token tokens[] = {{"material-theme", 0, 8},
                         {"glass-mode", 0, 3},
                         {"font", 9, 17},
                         {"radius", 1, 18},
                         {"icons", 14, 23},
                         {"speed", 120, 220},
                         {"opacity", 65, 100},
                         {"side-alpha", 0, 100},
                         {"toolbar-alpha", 0, 100},
                         {"tabs-alpha", 4, 40},
                         {"brightness", 0, 95},
                         {"width", 170, 320},
                         {"edge", 0, 50},
                         {"shadow", 0, 35},
                         {"motion", 0, 1},
                         {"contrast", 0, 1},
                         {"font-choice", 0, 1},
                         {"compact", 0, 1},
                         {"dots", 0, 1},
                         {"board-dark", 0, 1},
                         {"custom-accent", -1, 0},
                         {"custom-tint", -1, 0},
                         {NULL}};
static void settings(Shell *s);
static void theme_file(W *w, Shell *s) {
    W *r = gtk_widget_get_parent(w);
    const char *p = TXT(CHILD(r));
    if (!*p)
        return;
    if (EQ(gtk_widget_get_tooltip_text(w), "Export")) {
        J *root = json_object_new_object();
        json_object_object_add(root, "version", json_object_new_int(1));
        for (Token *t = tokens; t->k; t++) {
            S(v) = get(t->k, NULL);
            if (v)
                json_object_object_add(root, t->k, json_object_new_string(v));
        }
        g_autoptr(GFile) f = g_file_new_for_path(p);
        g_autoptr(GFileOutputStream) o = g_file_create(f, G_FILE_CREATE_PRIVATE, NULL, NULL);
        const char *data = encode(root);
        gboolean ok =
            o && g_output_stream_write_all(G_OUTPUT_STREAM(o), data, strlen(data), NULL, NULL, NULL) &&
            g_output_stream_close(G_OUTPUT_STREAM(o), NULL, NULL);
        gtk_editable_set_text(GTK_EDITABLE(CHILD(r)), ok ? "Exported" : "Use a new writable path");
        json_object_put(root);
        return;
    }
    GStatBuf st;
    S(body) = NULL;
    if (g_lstat(p, &st) || !S_ISREG(st.st_mode) || st.st_size > 16384 ||
        !g_file_get_contents(p, &body, NULL, NULL))
        return;
    J *root = json_tokener_parse(body);
    if (!root || json_object_get_int(json_object_object_get(root, "version")) != 1) {
        if (root)
            json_object_put(root);
        return;
    }
    sqlite3_exec(db, "BEGIN", NULL, NULL, NULL);
    for (Token *t = tokens; t->k; t++) {
        J *value = json_object_object_get(root, t->k);
        if (!value)
            continue;
        const char *v = json_object_get_string(value);
        if (!v)
            continue;
        if (t->min == -1) {
            GdkRGBA rgba;
            if (gdk_rgba_parse(&rgba, v)) {
                S(clean) = gdk_rgba_to_string(&rgba);
                put(t->k, clean);
            }
        } else
            num(t->k, CLAMP(json_object_get_int(value), t->min, t->max));
    }
    sqlite3_exec(db, "COMMIT", NULL, NULL, NULL);
    json_object_put(root);
    style();
    dismiss(w);
    settings(s);
}
static void color_update(GtkColorDialogButton *w, GParamSpec *p, void *k) {
    S(v) = gdk_rgba_to_string(gtk_color_dialog_button_get_rgba(w));
    put(k, v);
    style();
}
static void color_control(W *b, const char *name, const char *k, const char *def) {
    W *r = box(0, 10);
    APP(b, r);
    APP(r, wide(label(name)));
    S(v) = get(k, def);
    GdkRGBA rgba;
    gdk_rgba_parse(&rgba, v);
    GtkColorDialog *d = gtk_color_dialog_new();
    gtk_color_dialog_set_with_alpha(d, FALSE);
    W *w = gtk_color_dialog_button_new(d);
    gtk_color_dialog_button_set_rgba(GTK_COLOR_DIALOG_BUTTON(w), &rgba);
    APP(r, w);
    ON(w, "notify::rgba", color_update, (void *)k);
}
static void clear_index(W *w, Shell *s) {
    S(path) = g_build_filename(g_get_user_data_dir(), "prism", "search.sqlite", NULL);
    sqlite3 *ix = NULL;
    if (sqlite3_open_v2(path, &ix, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK &&
        sqlite3_exec(ix, "DELETE FROM docs; VACUUM", NULL, NULL, NULL) == SQLITE_OK)
        gtk_button_set_label(GTK_BUTTON(w), "Index cleared");
    else
        gtk_button_set_label(GTK_BUTTON(w), "Index empty or busy");
    sqlite3_close(ix);
}
static void settings(Shell *s) {
    W *b = dialog(s, "Settings", 550, 560), *n = gtk_notebook_new();
    APP(b, grow(n));
    W *a = pad(box(1, 12), 14);
    gtk_notebook_append_page(GTK_NOTEBOOK(n), scroll(a), gtk_label_new("Appearance"));
    W *sample = cl(box(0, 12), "glass");
    APP(a, sample);
    APP(sample, pad(brand_mark(40), 10));
    APP(sample, wide(cl(label("Appearance Studio"), "title")));
    btn(sample, NULL, "About PRISM", about_prism, s);
    setting(a, s, "Theme", "material-theme", 0, 0, 0);
    setting(a, s, "Material", "glass-mode", 0, 0, 0);
    APP(a, cl(label(composite() ? "Native alpha available • no compositor blur"
                                : "Native alpha unavailable • Soft Glass fallback"),
              "mini"));
    color_control(a, "Accent", "custom-accent", active.accent);
    color_control(a, "Glass tint", "custom-tint", active.tint);
    setting(a, s, "Native opacity", "opacity", 82, 65, 100);
    setting(a, s, "Sidebar opacity", "side-alpha", 24, 0, 100);
    setting(a, s, "Toolbar opacity", "toolbar-alpha", 45, 0, 100);
    setting(a, s, "Tab opacity", "tabs-alpha", 11, 4, 40);
    setting(a, s, "Sidebar width", "width", 190, 170, 320);
    setting(a, s, "Type size", "font", 10, 9, 17);
    setting(a, s, "Larger glyphs • DejaVu Sans", "font-choice", 0, 0, 0);
    setting(a, s, "Icons", "icons", 16, 14, 23);
    setting(a, s, "Corners", "radius", 10, 1, 18);
    setting(a, s, "Edge highlights", "edge", 16, 0, 50);
    setting(a, s, "Shadows", "shadow", 10, 0, 35);
    setting(a, s, "Ambient light", "brightness", 48, 0, 95);
    setting(a, s, "High contrast", "contrast", 0, 0, 0);
    setting(a, s, "Transition time (ms)", "speed", 160, 120, 220);
    setting(a, s, "Compact controls", "compact", 0, 0, 0);
    setting(a, s, "Animations", "motion", 1, 0, 0);
    setting(a, s, "Dark board", "board-dark", active.dark, 0, 0);
    setting(a, s, "Board grid", "dots", 1, 0, 0);
    for (W *r = CHILD(a); r; r = NEXT(r)) {
        W *w = gtk_widget_get_last_child(r);
        if (GTK_IS_SCALE(w))
            ON(w, "value-changed", scale_change, s);
    }
    W *files = box(0, 6);
    APP(a, files);
    APP(files, wide(entry("Theme JSON file path")));
    btn(files, NULL, "Export", theme_file, s);
    btn(files, NULL, "Import", theme_file, s);
    btn(a, NULL, "Reset appearance", reset_style, s);
    W *e = pad(box(1, 8), 12);
    gtk_notebook_append_page(GTK_NOTEBOOK(n), e, gtk_label_new("File Engines"));
    S(ver) = F("GTK %d.%d.%d   •   SQLite %s", gtk_get_major_version(), gtk_get_minor_version(),
               gtk_get_micro_version(), sqlite3_libversion());
    APP(e, label(ver));
    const char *eng[] = {"qpdf",  "pdftocairo", "pdftotext", "libreoffice",
                         "bwrap", "ffmpeg",     "tesseract", NULL};
    for (int i = 0; eng[i]; i++) {
        S(p) = g_find_program_in_path(eng[i]);
        S(t) = F("%s    %s", eng[i], p ? "•  Installed" : "•  Missing");
        APP(e, label(t));
    }
    APP(e, label("Transparency depends on compositor • no blur"));
    W *p = pad(box(1, 12), 12);
    gtk_notebook_append_page(GTK_NOTEBOOK(n), p, gtk_label_new("Privacy"));
    setting(p, s, "Record recent files and session", "history", 1, 0, 0);
    setting(p, s, "Start on", "startup", 0, 0, 0);
    W *power = pad(box(1, 12), 12);
    gtk_notebook_append_page(GTK_NOTEBOOK(n), power, gtk_label_new("Power User"));
    setting(power, s, "Show technical metadata", "power", 0, 0, 0);
    setting(power, s, "Ctrl+Shift+G / Y for Focus / Pure (default F / Z)", "alternate-reader-keys", 0,
            0, 0);
    S(stats) = F("SQLite %s    •    %d active jobs", sqlite3_libversion(), g_slist_length(running));
    APP(power, label(stats));
    S(path) = g_build_filename(g_get_user_data_dir(), "prism", "search.sqlite", NULL);
    GStatBuf statbuf;
    S(size) = g_format_size(g_stat(path, &statbuf) ? 0 : statbuf.st_size);
    S(amount) = F("Local text index   •   %s", size);
    APP(power, label(amount));
    btn(p, NULL, "Clear history and shelf", privacy_clear, s);
    btn(p, NULL, "Clear text index", clear_index, s);
    APP(p, label("Manual indexing only. Connect starts off."));
}
