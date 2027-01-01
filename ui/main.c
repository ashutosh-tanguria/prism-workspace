#include <gtksourceview/gtksource.h>
#include "codecs.h"
#include <sqlite3.h>
#include <math.h>
#include <unistd.h>
#include <sys/stat.h>
#include <signal.h>
#include <fcntl.h>
#include "scheduling.h"
#define W GtkWidget
#define BOX GTK_BOX
#define APP(b, x) gtk_box_append(BOX(b), x)
#define ON(w, s, f, d) g_signal_connect(w, s, G_CALLBACK(f), d)
#define F g_strdup_printf
#define S(x) g_autofree char *x
#define EQ(a, b) (g_strcmp0(a, b) == 0)
#define TXT(w) gtk_editable_get_text(GTK_EDITABLE(w))
#define CHILD(w) gtk_widget_get_first_child(w)
#define NEXT(w) gtk_widget_get_next_sibling(w)
typedef struct Shell Shell;
typedef struct {
    Shell *s;
    W *surface, *editor;
    W *root, *view, *pic, *bar, *title, *page, *media, *extra, *scroll, *engine_error;
    char *path, *kind, *pdf, *stamp, *draftkey;
    guint draft;
    int number, serial, count;
    W *strip, *list, *export;
    void *ink, *text, *flow;
    GHashTable *cache;
    gboolean dirty, pin;
    double zoom, pinch_base;
    guint zoom_tick;
    gboolean fit_width, invert, gallery;
    GdkTexture *original;
    gpointer board;
} Doc;
struct Shell {
    W *link, *pop, *nav, *sections, *foot, *stack, *home, *crumb;
    int mode, dropstart;
    char *forward;
    GtkDirectoryList *dir;
    GtkSelectionModel *selection;
    GtkFilter *filefilter;
    Doc *quick;
    W *win, *tabs, *side, *tools, *status, *files, *filegrid, *fileview, *address, *filter, *info, *split, *recent, *head;
    char *folder, *previous;
    gboolean cut, hidden, nav_key;
    int zen, previous_mode;
    W *island, *reader_pages, *reader_zoom, *reader_find, *folio;
    int panels;
};
static sqlite3 *db;
static GtkApplication *app;
static GtkCssProvider *css;
static char *temp, *exe;
static int sequence;
static void open_path(Shell *, const char *);
static void action(Shell *, const char *);
static void folder(Shell *, const char *);
static void inspect(Shell *);
static void style(void);
static void board_open(Shell *, const char *);
static void board_refresh_style(Doc *);
static void add_card(Doc *, const char *, double, double);
static void recent(Shell *);
static void page_view(Shell *, const char *);
static void location_update(Shell *);
static void pages_toggle(W *, Doc *);
static void page_count(Doc *, const char *);
static void format_buffer(W *, Doc *);
static void markdown(W *, Doc *);
static void msg(Shell *s, const char *t) { gtk_label_set_text(GTK_LABEL(s->status), t ? t : ""); }
static gboolean put(const char *k, const char *v) {
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(db, "INSERT OR REPLACE INTO state VALUES(?,?,unixepoch())", -1, &q, NULL)!=SQLITE_OK)
        return FALSE;
    sqlite3_bind_text(q, 1, k, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(q, 2, v, -1, SQLITE_TRANSIENT);
    gboolean ok = sqlite3_step(q) == SQLITE_DONE;
    if (!ok)
        g_warning("Local state write failed");
    sqlite3_finalize(q);
    return ok;
}
static char *get(const char *k, const char *def) {
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(db, "SELECT v FROM state WHERE k=?", -1, &q, NULL)!=SQLITE_OK)
        return g_strdup(def);
    sqlite3_bind_text(q, 1, k, -1, SQLITE_TRANSIENT);
    char *r = g_strdup(sqlite3_step(q) == SQLITE_ROW ? (const char *)sqlite3_column_text(q, 0) : def);
    sqlite3_finalize(q);
    return r;
}
static int pref(const char *k, int def) {
    S(v) = get(k, NULL);
    return v ? atoi(v) : def;
}
static void num(const char *k, int n) {
    S(v) = F("%d", n);
    put(k, v);
}
static W *box(int vertical, int gap) { return gtk_box_new(vertical, gap); }
static W *label(const char *t) {
    W *l = gtk_label_new(t);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END);
    return l;
}
static W *wide(W *w) {
    gtk_widget_set_hexpand(w, TRUE);
    return w;
}
static W *grow(W *w) {
    gtk_widget_set_vexpand(w, TRUE);
    return w;
}
static W *cl(W *w, const char *c) {
    gtk_widget_add_css_class(w, c);
    return w;
}
static W *pad(W *w, int n) {
    gtk_widget_set_margin_start(w, n);
    gtk_widget_set_margin_end(w, n);
    gtk_widget_set_margin_top(w, n);
    gtk_widget_set_margin_bottom(w, n);
    return w;
}
static W *scroll(W *w) {
    W *r = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(r), w);
    return grow(r);
}
static W *entry(const char *t) {
    W *w = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(w), t);
    return w;
}
static W *button(W *b, const char *icon, const char *t, GCallback f, void *d) {
    W *w = icon ? gtk_button_new_from_icon_name(icon) : gtk_button_new_with_label(t);
    gtk_widget_set_tooltip_text(w, t);
    cl(w, "flat");
    if (f)
        ON(w, "clicked", f, d);
    if (b)
        APP(b, w);
    return w;
}
#define btn(b, i, t, f, d) button(b, i, t, G_CALLBACK(f), d)
static void clear(W *b) {
    while (CHILD(b))
        gtk_box_remove(BOX(b), CHILD(b));
}
static gboolean sheet_keys(GtkEventControllerKey *c, guint k, guint code, GdkModifierType m, W *w) {
    if (k == GDK_KEY_Escape) {
        gtk_window_destroy(GTK_WINDOW(w));
        return TRUE;
    }
    return FALSE;
}
static GdkTexture *brand_texture(void) {
    static GdkTexture *texture;
    if (!texture) {
        g_autoptr(GBytes) svg = g_bytes_new_static(prism_svg, prism_svg_len);
        texture = gdk_texture_new_from_bytes(svg, NULL);
    }
    return texture;
}
static W *brand_mark(int size) {
    W *image = gtk_image_new_from_paintable(GDK_PAINTABLE(brand_texture()));
    gtk_image_set_pixel_size(GTK_IMAGE(image), size);
    return image;
}
static void about_prism(W *w, Shell *s) {
    gtk_show_about_dialog(GTK_WINDOW(s->win), "program-name", "PRISM", "version",
                          "0.1.1 · Experimental", "logo", brand_texture(), "comments",
                          "Beautiful by default. Invisible when needed. Powerful on demand.",
                          "license-type", GTK_LICENSE_GPL_3_0, NULL);
}
static W *dialog(Shell *s, const char *title, int x, int y) {
    W *w = cl(gtk_window_new(), "sheet");
    gtk_window_set_title(GTK_WINDOW(w), title);
    W *header = gtk_header_bar_new();
    gtk_window_set_titlebar(GTK_WINDOW(w), header);
    gtk_header_bar_set_decoration_layout(GTK_HEADER_BAR(header), ":close");
    GtkEventController *c = gtk_event_controller_key_new();
    ON(c, "key-pressed", sheet_keys, w);
    gtk_widget_add_controller(w, c);
    gtk_window_set_transient_for(GTK_WINDOW(w), GTK_WINDOW(s->win));
    gtk_window_set_modal(GTK_WINDOW(w), TRUE);
    gtk_window_set_destroy_with_parent(GTK_WINDOW(w), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(w), x, y);
    W *b = pad(box(1, 10), 16);
    gtk_window_set_child(GTK_WINDOW(w), b);
    gtk_window_present(GTK_WINDOW(w));
    return b;
}
static void dismiss(W *b) { gtk_window_destroy(GTK_WINDOW(gtk_widget_get_root(b))); }
static Doc *current(Shell *s) {
    GtkNotebook *n = GTK_NOTEBOOK(s->tabs);
    W *w = gtk_notebook_get_nth_page(n, gtk_notebook_get_current_page(n));
    return w ? g_object_get_data(G_OBJECT(w), "doc") : NULL;
}
static void command(W *w, Shell *s) { action(s, g_object_get_data(G_OBJECT(w), "act")); }
static W *cmd(W *b, Shell *s, const char *i, const char *t, const char *a) {
    W *w = btn(b, i, t, command, s);
    g_object_set_data_full(G_OBJECT(w), "act", g_strdup(a), g_free);
    return w;
}
static char *scratch(const char *ext) { return F("%s/job%d.%s", temp, ++sequence, ext); }
typedef struct {
    Shell *s;
    GWeakRef owner;
    char **argv;
    void (*finish)(Doc *, const char *);
    int serial;
    GSubprocess *p;
    gboolean cancelled, notify_failure;
    int priority;
} Job;
static void free_job_arguments(Job *j) {
    if (EQ(j->argv[2], "encrypt") || EQ(j->argv[2], "decrypt") || EQ(j->argv[2], "metadata") ||
        EQ(j->argv[2], "pdf-fill") || EQ(j->argv[2], "pdf-bookmarks-set"))
        unlink(j->argv[5]);
    if (EQ(j->argv[2], "space-pack") || EQ(j->argv[2], "office-export") || EQ(j->argv[2], "odf-export")) unlink(j->argv[4]);
    g_strfreev(j->argv);
}
static GQueue jobs;
static GSList *running;
static void pump(void);
static void complete(GObject *o, GAsyncResult *r, void *data) {
    Job *j = data;
    g_autofree gchar *err = NULL;
    gboolean ok = g_subprocess_communicate_utf8_finish(j->p, r, NULL, &err, NULL) &&
                  g_subprocess_get_successful(j->p);
    GObject *w = g_weak_ref_get(&j->owner);
    gboolean delivered = FALSE;
    if (w) {
        Doc *d = g_object_get_data(w, "doc");
        if (!j->cancelled && (!j->finish || (d && d->serial == j->serial))) {
            delivered = TRUE;
            if (ok && j->finish) {
                if (j->priority < 3 && !EQ(j->argv[2], "flow-render")) msg(j->s, "Ready");
                j->finish(d, j->argv[3]);
            } else if (ok) {
                S(m) = F("Saved  •  %s", j->argv[3]);
                msg(j->s, m);
            } else {
                if (j->finish && (EQ(j->argv[2], "flow-render") || j->notify_failure)) j->finish(d, j->argv[3]);
                if (d && d->engine_error && EQ(j->argv[2], "office")) {
                    W *hint = gtk_widget_get_first_child(d->engine_error);
                    gtk_label_set_text(GTK_LABEL(hint), err && *err ? g_strstrip(err)
                        : "Office preview interrupted. Retry or open a smaller file.");
                    gtk_widget_show(d->engine_error);
                }
                if (EQ(j->argv[2], "office"))
                    msg(j->s, "Office preview unavailable • see engine guidance in the viewer");
                else if (!EQ(j->argv[2], "flow-render") && j->priority < 3)
                    msg(j->s, err && *err ? g_strstrip(err)
                                          : "Operation failed • Check format and engine availability");
            }
        }
        g_object_unref(w);
    }
    if (j->finish && !delivered && g_str_has_prefix(j->argv[3], temp) &&
        j->argv[3][strlen(temp)] == '/') g_unlink(j->argv[3]);
    running = g_slist_remove(running, j);
    g_object_unref(j->p);
    g_weak_ref_clear(&j->owner);
    free_job_arguments(j);
    g_free(j);
    pump();
}
static void group_child(void *data) { setpgid(0, 0); }
static void pump(void) {
    while (g_slist_length(running) < 2 && !g_queue_is_empty(&jobs)) {
        int background = 0;
        for (GSList *r = running; r; r = r->next) background += ((Job *)r->data)->priority >= 2;
        Job *j = g_queue_peek_head(&jobs);
        if (!j->cancelled && !prism_job_admit(g_slist_length(running), background, j->priority)) break;
        g_queue_pop_head(&jobs);
        g_autoptr(GObject) w = g_weak_ref_get(&j->owner);
        if (!w || j->cancelled ||
            (j->finish && (!g_object_get_data(w, "doc") || ((Doc *)g_object_get_data(w, "doc"))->serial != j->serial))) {
            g_weak_ref_clear(&j->owner);
            free_job_arguments(j);
            g_free(j);
            continue;
        }
        g_autoptr(GSubprocessLauncher) l = g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_STDERR_PIPE |
                                                                     G_SUBPROCESS_FLAGS_STDOUT_SILENCE);
        g_subprocess_launcher_set_child_setup(l, group_child, NULL, NULL);
        j->p = g_subprocess_launcher_spawnv(l, (const char *const *)j->argv, NULL);
        if (!j->p) {
            if (j->priority < 3) msg(j->s, "Could not start worker");
            if (j->finish && (EQ(j->argv[2], "flow-render") || j->notify_failure))
                j->finish(g_object_get_data(w, "doc"), j->argv[3]);
            g_weak_ref_clear(&j->owner);
            free_job_arguments(j);
            g_free(j);
            continue;
        }
        running = g_slist_prepend(running, j);
        g_subprocess_communicate_utf8_async(j->p, NULL, NULL, complete, j);
    }
}
static gboolean job_matches(Job *j, Shell *s, Doc *d) {
    if (j->s != s) return FALSE;
    if (!d) return TRUE;
    g_autoptr(GObject) owner = g_weak_ref_get(&j->owner);
    return j->finish && owner == G_OBJECT(d->root);
}
static void cancel(Shell *s, Doc *d) {
    for (GList *l = jobs.head; l; l = l->next) {
        Job *j = l->data;
        if (job_matches(j, s, d))
            j->cancelled = TRUE;
    }
    for (GSList *l = running; l; l = l->next) {
        Job *j = l->data;
        if (job_matches(j, s, d)) {
            j->cancelled = TRUE;
            const char *pid = g_subprocess_get_identifier(j->p);
            if (pid && atoi(pid) > 1)
                kill(-atoi(pid), SIGKILL);
        }
    }
}
static gboolean preview_job_active(const char *path) {
    for (GList *l=jobs.head;l;l=l->next) {
        Job *j=l->data; if (!j->cancelled && EQ(j->argv[3],path)) return TRUE;
    }
    for (GSList *l=running;l;l=l->next) {
        Job *j=l->data; if (!j->cancelled && EQ(j->argv[3],path)) return TRUE;
    }
    return FALSE;
}
static void cancel_preview(const char *path) {
    for (GList *l = jobs.head; l; l = l->next) {
        Job *j = l->data;
        if ((EQ(j->argv[2], "flow-render") || EQ(j->argv[2],"mini")) && EQ(j->argv[3], path)) j->cancelled = TRUE;
    }
    for (GSList *l = running; l; l = l->next) {
        Job *j = l->data;
        if ((!EQ(j->argv[2], "flow-render") && !EQ(j->argv[2],"mini")) || !EQ(j->argv[3], path)) continue;
        j->cancelled = TRUE;
        const char *pid = g_subprocess_get_identifier(j->p);
        if (pid && atoi(pid) > 1) kill(-atoi(pid), SIGKILL);
    }
}
static void job(Shell *s, Doc *d, const char *op, const char *out, char **inputs,
                void (*fn)(Doc *, const char *)) {
    Job *j = g_new0(Job, 1);
    j->s = s;
    j->finish = fn;
    j->priority = prism_job_priority(op);
    j->notify_failure = EQ(op, "words") || EQ(op, "office-import") || EQ(op,"office-archive") || EQ(op, "space-mini") || EQ(op, "space-thumb") || EQ(op,"space-office");
    j->serial = d ? d->serial : 0;
    g_weak_ref_init(&j->owner, d ? d->root : s->win);
    j->argv = g_new0(char *, 5 + g_strv_length(inputs));
    j->argv[0] = g_strdup(exe);
    j->argv[1] = g_strdup("convert");
    j->argv[2] = g_strdup(op);
    j->argv[3] = g_strdup(out);
    for (int i = 0; inputs[i]; i++)
        j->argv[i + 4] = g_strdup(inputs[i]);
    if (j->priority < 3 && !EQ(op, "flow-render")) msg(s, "Processing…   •   Ctrl+Escape to cancel");
    // Stable priority order; background jobs cannot occupy both worker slots.
    GList *position = jobs.head;
    while (position && ((Job *)position->data)->priority <= j->priority) position = position->next;
    if (position) g_queue_insert_before(&jobs, position, j);
    else g_queue_push_tail(&jobs, j);
    pump();
}
#include <json-c/json.h>
typedef struct json_object J;
#define at json_object_array_get_idx
#define len(a) json_object_array_length(a)
#define push json_object_array_add
#define jd json_object_new_double
#define encode(o) json_object_to_json_string_ext(o, JSON_C_TO_STRING_PLAIN)
static void flow_switch(Doc *, int);
#include "ink.h"
static const char *symbol(const char *);
static void project_open(Shell *, const char *, const char *);
static void design_copy(W *, Doc *);
#include "doc.h"
#include "pages.h"
#include "browser.h"
#include "studio.h"
#include "style.h"
#include "canvas.h"
#include "shell.h"
#include "connect.h"
