// One reversible byte splice per edit group. The unchanged prefix and suffix
// (often megabytes of picture data) belong only to the live revision.
typedef struct {
    gsize start, removed, added;
    int page_before, page_after;
    char bytes[];
} ProjectEdit;

static gsize edit_size(ProjectEdit *e) { return sizeof(*e) + e->removed + e->added; }

static void remember_state(Studio *s) {
    const char *now = encode(s->root), *old = s->revision;
    if (old && !EQ(old, now)) {
        gsize a = strlen(old), b = strlen(now), start = 0;
        while (start < MIN(a, b) && old[start] == now[start])
            start++;
        while (a > start && b > start && old[a - 1] == now[b - 1]) {
            a--;
            b--;
        }
        g_queue_clear_full(&s->redo, g_free);
        gsize size = sizeof(ProjectEdit) + (a - start) + (b - start);
        gsize total = size;
        for (GList *it = s->undo.head; it; it = it->next)
            total += edit_size(it->data);
        while (s->undo.length && (s->undo.length >= 128 || total > PROJECT_LIMIT)) {
            ProjectEdit *last = g_queue_pop_tail(&s->undo);
            total -= edit_size(last);
            g_free(last);
        }
        if (size <= PROJECT_LIMIT) {
            ProjectEdit *e = g_malloc(size);
            *e = (ProjectEdit){start, a - start, b - start, s->revision_page, s->index};
            memcpy(e->bytes, old + start, e->removed);
            memcpy(e->bytes + e->removed, now + start, e->added);
            g_queue_push_head(&s->undo, e);
        }
    }
    if (!EQ(old, now)) {
        g_free(s->revision);
        s->revision = g_strdup(now);
    }
    s->revision_page = s->index;
}

static gboolean replay_edit(Studio *s, gboolean undo) {
    remember_state(s); // Include typing that has not reached the autosave timer.
    GQueue *from = undo ? &s->undo : &s->redo;
    ProjectEdit *e = g_queue_peek_head(from);
    if (!e)
        return FALSE;
    gsize remove = undo ? e->added : e->removed, add = undo ? e->removed : e->added;
    const char *src = s->revision, *replacement = e->bytes + (undo ? 0 : e->removed);
    gsize length = strlen(src);
    if (e->start + remove > length)
        return FALSE;
    S(next) = g_malloc(length - remove + add + 1);
    memcpy(next, src, e->start);
    memcpy(next + e->start, replacement, add);
    memcpy(next + e->start + add, src + e->start + remove, length - e->start - remove + 1);
    J *root = parse_project(next, length - remove + add);
    if (!root)
        return FALSE;
    g_queue_push_head(undo ? &s->redo : &s->undo, g_queue_pop_head(from));
    json_object_put(s->root);
    s->root = root;
    s->pages = field(root, "pages");
    s->index = s->revision_page = undo ? e->page_before : e->page_after;
    s->p = at(s->pages, s->index);
    g_free(s->revision);
    s->revision = g_steal_pointer(&next);
    return TRUE;
}
