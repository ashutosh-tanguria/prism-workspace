#include "../ui/main.c"
#include <assert.h>

int main(void) {
    assert(g_mkdir("from", 0700) == 0 && g_mkdir("to", 0700) == 0);
    assert(g_file_set_contents("from/a.txt", "one", -1, NULL));
    assert(g_file_set_contents("from/b.txt", "two", -1, NULL));
    assert(g_mkdir("from/dir", 0700) == 0);
    assert(symlink("a.txt", "from/link") == 0);
    GListStore *store = g_list_store_new(G_TYPE_FILE_INFO);
    Shell shell = {.folder = "from", .selection = GTK_SELECTION_MODEL(gtk_multi_selection_new(G_LIST_MODEL(store)))};
    const char *names[] = {"a.txt", "dir", "b.txt"};
    for (int i = 0; i < 3; i++) {
        g_autoptr(GFileInfo) info = g_file_info_new();
        g_file_info_set_name(info, names[i]);
        g_file_info_set_file_type(info, i == 1 ? G_FILE_TYPE_DIRECTORY : G_FILE_TYPE_REGULAR);
        g_list_store_append(store, info);
    }
    assert(adjacent_file(&shell, 0, 1) == 2 && adjacent_file(&shell, 2, -1) == 0);
    assert(adjacent_file(&shell, 2, 1) == GTK_INVALID_LIST_POSITION);
    gtk_selection_model_select_item(shell.selection, 0, FALSE);
    gtk_selection_model_select_item(shell.selection, 2, FALSE);
    g_autoptr(GPtrArray) paths = file_snapshot(&shell);
    g_list_store_remove_all(store);
    assert(paths->len == 2);
    for (int i = 0; i < 2; i++)
        assert(file_operation(paths->pdata[i], "to", FALSE, NULL));
    assert(!file_operation("from/dir", "to", FALSE, NULL));
    assert(!file_operation("from/link", "to", FALSE, NULL));
    assert(g_file_set_contents("from/a.txt", "changed", -1, NULL));
    assert(!file_operation("from/a.txt", "to", FALSE, NULL));
    assert(!file_operation("from/a.txt", "to", TRUE, NULL));
    assert(g_file_test("from/a.txt", G_FILE_TEST_EXISTS));
    S(body) = NULL;
    assert(g_file_get_contents("to/a.txt", &body, NULL, NULL) && EQ(body, "one"));
    assert(g_unlink("to/b.txt") == 0);
    assert(file_operation("from/b.txt", "to", TRUE, NULL));
    assert(!g_file_test("from/b.txt", G_FILE_TEST_EXISTS));
    assert(g_file_test("to/b.txt", G_FILE_TEST_IS_REGULAR));
    g_object_unref(shell.selection);
}
