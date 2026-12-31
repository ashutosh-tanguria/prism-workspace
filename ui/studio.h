static const char *ops[] = {"merge",      "pages",    "rotate",      "compress",     "render", "text",
                            "images-pdf", "png",      "jpeg",        "rotate-image", "flip",   "office",
                            "csv-json",   "json-csv", "format-json", "extract",      "ocr",    "mp3",
                            "wav",        "insert",   "replace",     "csv-sheet", "crop", NULL};
static const char *exts[] = {"pdf", "pdf", "pdf", "pdf", "png",  "txt",  "pdf",  "png",
                             "jpg", "png", "png", "pdf", "json", "csv",  "json", "files",
                             "txt", "mp3", "wav", "pdf", "pdf",  "prism", "pdf"};
static gboolean supports(Doc *d, int i) {
    if (!d)
        return FALSE;
    if (EQ(d->kind, "PDF"))
        return i <= 5 || i == 19 || i == 20 || i == 22;
    if (EQ(d->kind, "Image"))
        return (i >= 6 && i <= 10) || i == 16;
    if (EQ(d->kind, "Office"))
        return i == 11;
    if (EQ(d->kind, "Text"))
        return (i == 11 && g_str_has_suffix(d->path, ".txt")) ||
               ((i == 12 || i == 21) && g_str_has_suffix(d->path, ".csv")) ||
               ((i == 13 || i == 14) && g_str_has_suffix(d->path, ".json"));
    return (EQ(d->kind, "Media") && (i == 17 || i == 18)) || (EQ(d->kind, "Archive") && i == 15);
}
static void convert_run(W *w, Shell *s) {
    W *b = gtk_widget_get_parent(w), *pick = NEXT(CHILD(b)), *list = NEXT(pick), *arg = NEXT(list),
      *out = NEXT(arg);
    guint i = ((int *)g_object_get_data(G_OBJECT(pick),
                                        "mapping"))[gtk_drop_down_get_selected(GTK_DROP_DOWN(pick))];
    const char *op = ops[i];
    if (!g_path_is_absolute(TXT(out))) {
        gtk_widget_grab_focus(out);
        return;
    }
    g_autoptr(GPtrArray) paths = g_ptr_array_new();
    for (W *r = CHILD(list); r; r = NEXT(r))
        if (gtk_check_button_get_active(GTK_CHECK_BUTTON(r)))
            g_ptr_array_add(paths, g_object_get_data(G_OBJECT(r), "p"));
    if (!paths->len)
        return;
    if (i == 19 || i == 20) {
        if (paths->len != 2 || !*TXT(arg)) {
            gtk_label_set_text(GTK_LABEL(NEXT(out)),
                               "Check two PDFs in tab order and enter the base page");
            return;
        }
        job(s, NULL, op, TXT(out), (char *[]){paths->pdata[0], paths->pdata[1], (char *)TXT(arg), NULL},
            NULL);
    } else if (i == 0 || i == 6) {
        g_ptr_array_add(paths, NULL);
        job(s, NULL, op, TXT(out), (char **)paths->pdata, NULL);
    } else
        for (guint j = 0; j < paths->len; j++) {
            char *p = paths->pdata[j];
            S(name) = g_path_get_basename(p);
            S(dest) =
                paths->len > 1 ? F("%s/%s.prism.%s", TXT(out), name, exts[i]) : g_strdup(TXT(out));
            job(s, NULL, op, dest,
                (char *[]){
                    p, *TXT(arg) && ((i >= 1 && i <= 2) || i == 4 || i == 7 || i == 22) ? (char *)TXT(arg) : NULL,
                    NULL},
                NULL);
        }
    dismiss(b);
}
static void convert(Shell *s) {
    W *b = dialog(s, "Conversion Studio", 510, 320);
    APP(b, cl(label("Export a new file"), "section"));
    const char *names[] = {"Merge PDFs in tab order",
                           "Extract / reorder PDF pages",
                           "Rotate PDF page 90°",
                           "Compress PDF • lossless",
                           "PDF page → PNG",
                           "PDF → text",
                           "Images → PDF in tab order",
                           "PNG / resize to fit",
                           "JPEG",
                           "Rotate image → PNG",
                           "Flip horizontally → PNG",
                           "Office → PDF",
                           "CSV → JSON",
                           "JSON records → CSV",
                           "Format & validate JSON",
                           "Extract archive to new folder",
                           "OCR → text",
                           "Audio → MP3",
                           "Audio → WAV",
                           "Insert second PDF before page • tab order",
                           "Replace page with second PDF • tab order",
                           "CSV → editable .prism sheet",
                           "Crop PDF margins • visual only",
                           NULL};
    Doc *source = current(s);
    int *map = g_new0(int, G_N_ELEMENTS(names));
    int count = 0;
    const char *choices[G_N_ELEMENTS(names)] = {0};
    for (int i = 0; names[i]; i++)
        if (supports(source, i)) {
            map[count] = i;
            choices[count++] = names[i];
        }
    if (!count) {
        g_free(map);
        dismiss(b);
        msg(s, "Select a PDF, Office, image, archive, media, TXT, CSV or JSON tab");
        return;
    }
    W *pick = gtk_drop_down_new_from_strings(choices);
    g_object_set_data_full(G_OBJECT(pick), "mapping", map, g_free);
    APP(b, pick);
    W *list = box(1, 3);
    APP(b, list);
    GtkNotebook *n = GTK_NOTEBOOK(s->tabs);
    Doc *d = current(s);
    for (int i = 0; i < gtk_notebook_get_n_pages(n); i++) {
        Doc *t = g_object_get_data(G_OBJECT(gtk_notebook_get_nth_page(n, i)), "doc");
        if (!g_file_test(t->path, G_FILE_TEST_IS_REGULAR) || !supports(t, map[0]))
            continue;
        S(name) = g_path_get_basename(t->path);
        W *c = gtk_check_button_new_with_label(name);
        gtk_check_button_set_active(GTK_CHECK_BUTTON(c),
                                    s->dropstart >= 0 ? i >= s->dropstart : t == d);
        g_object_set_data_full(G_OBJECT(c), "p", g_strdup(t->path), g_free);
        APP(list, c);
    }
    if (!CHILD(list)) {
        dismiss(b);
        msg(s, "Open source files first");
        choose(s);
        return;
    }
    W *param = entry(EQ(d->kind, "PDF") ? "Page/order or crop all:5,5,5,5 (top,right,bottom,left %)" : "Optional PNG max size (px)");
    APP(b, param);
    gtk_widget_set_visible(param, EQ(d->kind, "PDF") || EQ(d->kind, "Image"));
    APP(b, entry("Absolute output path • existing folder for batches"));
    APP(b, cl(label("Uses saved files. Existing outputs are never replaced."), "dim-label"));
    cl(btn(b, NULL, "Export", convert_run, s), "suggested-action");
}
