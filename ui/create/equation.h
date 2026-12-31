// Linear notation mirrors the native OMML reader: (a)/(b), x^(2), x_(1),
// √(x), ∑_(i=1)^(n), ∫_(0)^(1), and semicolon-separated matrix rows.
static const char *equation_presets[] = {
    "Fraction — (a)/(b)",
    "Superscript — x^(2)",
    "Subscript — x_(1)",
    "Square root — √(x)",
    "Sum — ∑_(i=1)^(n) (x_(i))",
    "Integral — ∫_(0)^(1) (f(x)) dx",
    "Matrix — [a, b ; c, d]",
    "Custom",
    NULL
};
static const char *equation_values[] = {
    "(a)/(b)", "x^(2)", "x_(1)", "√(x)",
    "∑_(i=1)^(n) (x_(i))", "∫_(0)^(1) (f(x)) dx", "[a, b ; c, d]", ""
};
static void equation_preset_changed(W *drop, GParamSpec *spec, W *input) {
    guint i = gtk_drop_down_get_selected(GTK_DROP_DOWN(drop));
    if (i < G_N_ELEMENTS(equation_values) - 1)
        gtk_editable_set_text(GTK_EDITABLE(input), equation_values[i]);
}
static void equation_insert(W *w, Studio *s) {
    W *input = g_object_get_data(G_OBJECT(w), "equation");
    S(text) = g_strdup(TXT(input));
    g_strstrip(text);
    gsize n = strlen(text);
    if (n < 1 || n > 4096 || !g_utf8_validate(text, n, NULL)) {
        msg(s->d->s, "Enter 1–4096 bytes of equation notation");
        return;
    }
    if (s->kind == DOCUMENT) {
        remember_state(s);
        GtkTextBuffer *b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(s->body));
        S(body) = body_text(s->body);
        S(line) = F("%s%s\n", (*body && body[strlen(body) - 1] != '\n') ? "\n" : "", text);
        GtkTextIter end;
        gtk_text_buffer_get_end_iter(b, &end);
        gtk_text_buffer_insert(b, &end, line, -1);
        studio_save(s);
    } else if (s->kind == SLIDES) {
        J *layers = field(s->p, "layers");
        if (len(layers) >= 64) {
            msg(s->d->s, "Slide object limit reached");
            return;
        }
        remember_state(s);
        J *l = json_object_new_object();
        setj(l, "type", jd(2));
        setj(l, "text", js(text));
        setj(l, "x", jd(85));
        setj(l, "y", jd(250));
        setj(l, "w", jd(360));
        setj(l, "h", jd(60));
        setj(l, "size", jd(24));
        setj(l, "align", jd(1));
        setj(l, "bold", jd(0));
        setj(l, "italic", jd(0));
        setj(l, "equation", jd(1));
        push(layers, l);
        s->selected = len(layers) - 1;
        slide_sync_controls(s);
        studio_save(s);
    } else {
        msg(s->d->s, "Equations are available in Documents and Slides");
        return;
    }
    dismiss(w);
}
static void equation_dialog(W *w, Studio *s) {
    W *body = dialog(s->d->s, "Insert equation", 480, 250);
    APP(body, cl(label("Template"), "muted"));
    W *preset = gtk_drop_down_new_from_strings(equation_presets);
    APP(body, preset);
    APP(body, cl(label("Linear notation"), "muted"));
    W *input = entry("(a)/(b)");
    gtk_entry_set_max_length(GTK_ENTRY(input), 4096);
    gtk_editable_set_text(GTK_EDITABLE(input), equation_values[0]);
    APP(body, input);
    ON(preset, "notify::selected", equation_preset_changed, input);
    W *apply = cl(btn(body, NULL, "Insert equation", equation_insert, s), "suggested-action");
    g_object_set_data(G_OBJECT(apply), "equation", input);
    gtk_widget_grab_focus(input);
}
