// Persistent card identities survive undo, reordering and asynchronous pickers.
static int card_page(J *node) {
    double page = val(node, "prismPage");
    return page >= 1 && page <= 1000000 && page == floor(page) ? (int)page : 0;
}
static gboolean card_paged(const char *path) {
    const char *ext = strrchr(path, '.');
    return ext && (!g_ascii_strcasecmp(ext, ".pdf") || !g_ascii_strcasecmp(ext, ".pptx") ||
                   !g_ascii_strcasecmp(ext, ".ppt") || !g_ascii_strcasecmp(ext, ".odp"));
}
static J *card_find(Board *b, const char *id) {
    if (b && id)
        for (size_t i = 0; i < len(b->nodes); i++) {
            J *n = at(b->nodes, i);
            if (EQ(str(n, "id"), id))
                return n;
        }
    return NULL;
}
static gboolean card_replace(Board *b, const char *id, const char *before, const char *path) {
    J *n = card_find(b, id);
    if (!n || !before || !EQ(str(n, "file"), before) || !path ||
        !g_path_is_absolute(path) || !g_utf8_validate(path, -1, NULL) ||
        !g_file_test(path, G_FILE_TEST_IS_REGULAR))
        return FALSE;
    checkpoint(b);
    setj(n, "file", js(path));
    if (!card_paged(path))
        json_object_object_del(n, "prismPage");
    return TRUE;
}
typedef struct {
    GWeakRef owner;
    char *id, *path;
    W *page, *expanded, *note, *collection, *locked;
} CardEditor;
static CardEditor *card_editor(Board *b, J *n) {
    CardEditor *e = g_new0(CardEditor, 1);
    g_weak_ref_init(&e->owner, b->d->root);
    e->id = g_strdup(str(n, "id"));
    e->path = g_strdup(str(n, "file"));
    return e;
}
static void card_editor_free(gpointer data) {
    CardEditor *e = data;
    g_weak_ref_clear(&e->owner);
    g_free(e->id);
    g_free(e->path);
    g_free(e);
}
static void card_relinked(GtkNativeDialog *dialog, int response, CardEditor *e) {
    g_autoptr(GObject) owner = g_weak_ref_get(&e->owner);
    Board *b = owner ? g_object_get_data(owner, "board") : NULL;
    if (b && response == GTK_RESPONSE_ACCEPT) {
        g_autoptr(GFile) file = gtk_file_chooser_get_file(GTK_FILE_CHOOSER(dialog));
        S(path) = file ? g_file_get_path(file) : NULL;
        if (card_replace(b, e->id, e->path, path)) {
            persist(b);
            msg(b->d->s, "Link updated • Undo restores the previous file");
        } else
            msg(b->d->s, "Card changed or file unavailable • link unchanged");
    }
    card_editor_free(e);
    g_object_unref(dialog);
}
static void card_choose(Board *b, J *n) {
    GtkFileChooserNative *picker = gtk_file_chooser_native_new("Locate linked file",
        GTK_WINDOW(b->d->s->win), GTK_FILE_CHOOSER_ACTION_OPEN, "Relink", "Cancel");
    gtk_native_dialog_set_modal(GTK_NATIVE_DIALOG(picker), TRUE);
    ON(picker, "response", card_relinked, card_editor(b, n));
    gtk_native_dialog_show(GTK_NATIVE_DIALOG(picker));
}
static void card_change_file(W *w, CardEditor *e) {
    g_autoptr(GObject) owner = g_weak_ref_get(&e->owner);
    Board *b = owner ? g_object_get_data(owner, "board") : NULL;
    J *n = card_find(b, e->id);
    dismiss(w);
    if (n) card_choose(b, n);
}
static void card_apply(W *w, CardEditor *e) {
    g_autoptr(GObject) owner = g_weak_ref_get(&e->owner);
    Board *b = owner ? g_object_get_data(owner, "board") : NULL;
    J *n = card_find(b, e->id);
    if (n && EQ(str(n, "file"), e->path)) {
        checkpoint(b);
        setj(n,"locked",json_object_new_boolean(gtk_check_button_get_active(GTK_CHECK_BUTTON(e->locked))));
        S(collection)=g_strdup(TXT(e->collection));
        g_strstrip(collection);
        if (*collection) setj(n,"prismCollection",js(collection));
        else json_object_object_del(n,"prismCollection");
        if (e->page) {
            gtk_spin_button_update(GTK_SPIN_BUTTON(e->page));
            int p = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(e->page));
            if (p) setj(n, "prismPage", jd(p));
            else json_object_object_del(n, "prismPage");
        }
        if (e->note) {
            GtkTextBuffer *text = gtk_text_view_get_buffer(GTK_TEXT_VIEW(e->note));
            GtkTextIter a, z;
            gtk_text_buffer_get_bounds(text, &a, &z);
            S(value) = gtk_text_buffer_get_text(text, &a, &z, FALSE);
            setj(n, "text", js(value));
        }
        gboolean large = gtk_check_button_get_active(GTK_CHECK_BUTTON(e->expanded));
        if (!json_object_get_boolean(field(n,"locked")) && large != (card_width(n) >= 400)) {
            setj(n, "width", jd(large ? 460 : 215));
            setj(n, "height", jd(large ? 360 : e->path ? 184 : 112));
        }
        persist(b);
    }
    dismiss(w);
}
static void card_options(Board *b, J *n) {
    CardEditor *e = card_editor(b, n);
    W *sheet = dialog(b->d->s, e->path ? "Linked resource" : "Edit note", 380, 180);
    g_object_set_data_full(G_OBJECT(sheet), "card", e, card_editor_free);
    if (e->path) {
        W *path = label(e->path);
        gtk_label_set_ellipsize(GTK_LABEL(path), PANGO_ELLIPSIZE_MIDDLE);
        gtk_label_set_max_width_chars(GTK_LABEL(path), 42);
        gtk_widget_set_tooltip_text(path, e->path);
        APP(sheet, path);
        if (card_paged(e->path)) {
            W *row = box(0, 10);
            APP(row, wide(label("Page or slide • 0 resumes reading")));
            e->page = gtk_spin_button_new_with_range(0, 1000000, 1);
            gtk_spin_button_set_value(GTK_SPIN_BUTTON(e->page), card_page(n));
            APP(row, e->page);
            APP(sheet, row);
        }
        btn(sheet, NULL, "Relink file…", card_change_file, e);
    } else {
        e->note = gtk_text_view_new();
        gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(e->note), GTK_WRAP_WORD_CHAR);
        gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(e->note)), str(n,"text") ?: "", -1);
        W *editor = scroll(e->note);
        gtk_widget_set_size_request(editor, 320, 160);
        APP(sheet, grow(editor));
    }
    e->collection=entry("Collection path • Course/Week 1");
    gtk_entry_set_max_length(GTK_ENTRY(e->collection),160);
    gtk_editable_set_text(GTK_EDITABLE(e->collection),str(n,"prismCollection") ?: "");
    APP(sheet,e->collection);
    APP(sheet,cl(label("Shift-drag moves this collection and its subcollections"),"mini"));
    e->expanded = gtk_check_button_new_with_label("Expanded card");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(e->expanded), card_width(n) >= 400);
    APP(sheet, e->expanded);
    e->locked=gtk_check_button_new_with_label("Lock position and size");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(e->locked),json_object_get_boolean(field(n,"locked")));
    APP(sheet,e->locked);
    cl(btn(sheet, NULL, "Apply", card_apply, e), "suggested-action");
}
static void card_open(Board *b, J *n) {
    const char *sub = str(n, "prismSubBoard");
    if (sub && *sub) { board_open(b->d->s, sub); return; }
    const char *file = str(n, "file");
    if (!file) { card_options(b, n); return; }
    if (g_path_is_absolute(file) && !g_file_test(file, G_FILE_TEST_EXISTS)) {
        msg(b->d->s, "Linked file missing • choose its new location");
        card_choose(b, n);
        return;
    }
    int page = card_page(n);
    Shell *shell = b->d->s;
    open_path(shell, file);
    Doc *d = current(shell);
    if (!page || !d || !EQ(d->path, file) || page == d->number)
        return;
    if (d->pdf)
        turn_page(d, page - d->number);
    else if (EQ(d->kind, "Office"))
        d->number = page; // Conversion is asynchronous. office_ready reads this value.
}
