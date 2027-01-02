/* The file operation engine on real files: delete really removes, move really moves. */
#include "nema-files.h"
#include <glib/gstdio.h>
#include <unistd.h>

static char *root, *other;   /* other: a folder on a second filesystem, or NULL */

static char *P(const char *base, const char *rel) { return g_build_filename(base, rel, NULL); }
static void put(const char *path, const char *text)
{
    char *dir = g_path_get_dirname(path);
    g_mkdir_with_parents(dir, 0700);
    g_assert_true(g_file_set_contents(path, text, -1, NULL));
    g_free(dir);
}
static gboolean there(const char *path) { struct stat st; return lstat(path, &st) == 0; }
static gboolean has(const char *path, const char *text)
{
    char *got = NULL;
    gboolean ok = g_file_get_contents(path, &got, NULL, NULL) && !strcmp(got, text);
    g_free(got);
    return ok;
}
static gboolean stop(gpointer loop) { g_main_loop_quit(loop); return G_SOURCE_REMOVE; }
static void settle(void)
{
    GMainLoop *loop = g_main_loop_new(NULL, FALSE);
    g_timeout_add(900, stop, loop);
    g_main_loop_run(loop);
    g_main_loop_unref(loop);
}
static void run(NfOpKind kind, const char *src, const char *dest)
{
    GList *l = g_list_append(NULL, g_file_new_for_path(src));
    GFile *d = dest ? g_file_new_for_path(dest) : NULL;
    nf_ops_start(NULL, kind, l, d);
    g_list_free_full(l, g_object_unref);
    g_clear_object(&d);
    settle();
}
static int replace(GFile *s, GFile *d, gboolean *all) { (void)s; (void)d; *all = TRUE; return NF_C_REPLACE; }

static void test_delete(void)
{
    char *f = P(root, "del/a.txt"), *dir = P(root, "del/tree"), *deep = P(root, "del/tree/x/y/z");
    char *keep = P(root, "keep/k"), *link = P(root, "del/link"), *kdir = P(root, "keep");
    put(f, "1"); put(deep, "2"); put(keep, "safe");
    g_assert_cmpint(symlink(kdir, link), ==, 0);
    run(NF_DELETE, f, NULL);    g_assert_false(there(f));
    run(NF_DELETE, dir, NULL);  g_assert_false(there(dir));
    run(NF_DELETE, link, NULL); g_assert_false(there(link));
    g_assert_true(has(keep, "safe"));        /* a link is removed, never what it points to */
}
static void move_case(const char *to_base, const char *name)
{
    char *src = P(root, name), *to = P(to_base, "moved");
    char *f = P(src, "sub/f"), *empty = P(src, "empty");
    put(f, "data"); g_mkdir_with_parents(empty, 0700); g_mkdir_with_parents(to, 0700);
    run(NF_MOVE, src, to);
    char *nf = g_build_filename(to, name, "sub/f", NULL), *ne = g_build_filename(to, name, "empty", NULL);
    g_assert_false(there(src));
    g_assert_true(has(nf, "data"));
    g_assert_true(there(ne));
}
static void test_move(void) { move_case(root, "m1"); }
static void test_move_other_disk(void)
{
    if (!other) { g_test_skip("no second filesystem"); return; }
    move_case(other, "m2");
}
static void test_move_replace(void)
{
    char *a = P(root, "r/from/f"), *b = P(root, "r/to/f"), *to = P(root, "r/to");
    put(a, "new"); put(b, "old");
    run(NF_MOVE, a, to);
    g_assert_false(there(a));
    g_assert_true(has(b, "new"));
}
static void test_copy_keeps_source(void)
{
    char *a = P(root, "c/from/f"), *to = P(root, "c/to"), *b = P(root, "c/to/f");
    put(a, "x"); g_mkdir_with_parents(to, 0700);
    run(NF_COPY, a, to);
    g_assert_true(has(a, "x") && has(b, "x"));
}

static void activate(GApplication *app, int *status)
{
    g_application_hold(app);
    *status = g_test_run();
    g_application_release(app);
}
static void test_drop_kind(void)
{
    GFile *here = g_file_new_for_path(root);
    GList *files = g_list_prepend(NULL, here);
    const GdkDragAction both = GDK_ACTION_COPY | GDK_ACTION_MOVE;
    g_assert_cmpint(nf_drop_kind(GDK_ACTION_MOVE, FALSE, files, here), ==, NF_MOVE);
    g_assert_cmpint(nf_drop_kind(GDK_ACTION_COPY, FALSE, files, here), ==, NF_COPY);
    if (other) {          /* a plain drag to another filesystem must keep the original */
        GFile *there = g_file_new_for_path(other);
        g_assert_cmpint(nf_drop_kind(GDK_ACTION_MOVE, FALSE, files, there), ==, NF_COPY);
        g_assert_cmpint(nf_drop_kind(both, FALSE, files, there), ==, NF_COPY);
        g_assert_cmpint(nf_drop_kind(GDK_ACTION_MOVE, TRUE, files, there), ==, NF_MOVE);
        g_object_unref(there);
    } else {
        g_test_skip("no second filesystem");
    }
    g_list_free(files);
    g_object_unref(here);
}
int main(int argc, char **argv)
{
    gtk_test_init(&argc, &argv, NULL);
    root = g_dir_make_tmp("nf-ops-XXXXXX", NULL);
    char tmpl[] = "/dev/shm/nf-ops-XXXXXX";
    struct stat a, b;
    if (g_mkdtemp(tmpl) && !stat(tmpl, &a) && !stat(root, &b) && a.st_dev != b.st_dev)
        other = g_strdup(tmpl);
    g_setenv("XDG_DATA_HOME", root, TRUE);
    nf_conflict_hook = replace;
    g_test_add_func("/ops/delete", test_delete);
    g_test_add_func("/ops/drop-kind", test_drop_kind);
    g_test_add_func("/ops/move", test_move);
    g_test_add_func("/ops/move-other-disk", test_move_other_disk);
    g_test_add_func("/ops/move-replace", test_move_replace);
    g_test_add_func("/ops/copy", test_copy_keeps_source);
    int status = 1;
    GtkApplication *app = gtk_application_new("org.nema.FilesTest", G_APPLICATION_NON_UNIQUE);
    g_signal_connect(app, "activate", G_CALLBACK(activate), &status);
    g_application_run(G_APPLICATION(app), 0, NULL);
    return status;
}
