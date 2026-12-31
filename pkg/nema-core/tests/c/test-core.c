/* Unit tests of the C ports. Run with: make check */
#include "nema-a11y-logic.h"
#include "nema-automount-wanted.h"
#include "nema-common.h"
#include "nema-display-logic.h"
#include "nema-distro.h"
#include "nema-geometry.h"
#include "nema-network-logic.h"
#include "nema-history.h"
#include "nema-i18n.h"
#include "nema-updates.h"

#include <glib/gstdio.h>
#include <string.h>

static void test_format(void)
{
    const char *args[] = { "20", "x" };
    g_autofree char *a = nema_format("%s%% left", args, 1);
    g_autofree char *b = nema_format("%s and %s", args, 2);

    g_assert_cmpstr(a, ==, "20% left");
    g_assert_cmpstr(b, ==, "20 and x");
    g_assert_null(nema_format("%s", args, 2));
    g_assert_null(nema_format("%s %s", args, 1));
    g_assert_null(nema_format("%n", args, 1));
    g_assert_null(nema_format("%d", args, 1));
    g_assert_null(nema_format("trailing %", args, 0));
}

static void test_language(void)
{
    static const char *vars[] = { "NEMA_LANG", "NEMA_CONF", "LC_ALL", "LC_MESSAGES", "LANGUAGE", "LANG" };
    struct { const char *lang, *expected; } cases[] = {
        { "ar_EG.UTF-8", "ar" }, { "FR", "fr" }, { "C", "en" }, { "POSIX", "en" }, { "", "en" },
    };

    for (gsize i = 0; i < G_N_ELEMENTS(vars); i++)
        g_unsetenv(vars[i]);
    g_setenv("NEMA_CONF", "/nonexistent", TRUE);
    for (gsize i = 0; i < G_N_ELEMENTS(cases); i++) {
        g_autofree char *got = NULL;

        g_setenv("LANG", cases[i].lang, TRUE);
        got = nema_language();
        g_assert_cmpstr(got, ==, cases[i].expected);
    }
}

static void test_translate(void)
{
    g_autofree char *dir = g_dir_make_tmp("nema-XXXXXX", NULL);
    g_autofree char *i18n = g_build_filename(dir, "i18n", NULL);
    g_autofree char *tsv = g_build_filename(i18n, "xx.tsv", NULL);
    g_autofree char *a = NULL;
    g_autofree char *b = NULL;

    g_assert_cmpint(g_mkdir(i18n, 0700), ==, 0);
    g_assert_true(g_file_set_contents(tsv, "# c\nno tab\nOne\\nTwo\tUno\\nDos\n", -1, NULL));
    g_setenv("NEMA_SHARE", dir, TRUE);
    a = nema_translate("One\nTwo", "xx", NULL);
    b = nema_translate("Unknown", "xx", NULL);
    g_assert_cmpstr(a, ==, "Uno\nDos");
    g_assert_cmpstr(b, ==, "Unknown");
    g_unsetenv("NEMA_SHARE");
    g_remove(tsv);
    g_rmdir(i18n);
    g_rmdir(dir);
}

static void test_manager(void)
{
    struct { const char *text; NemaManager pm; } cases[] = {
        { "ID=arch\n", NEMA_PACMAN }, { "ID=ubuntu\nID_LIKE=debian\n", NEMA_APT },
        { "ID=fedora\n", NEMA_DNF }, { "ID=linuxmint\nID_LIKE=\"ubuntu debian\"\n", NEMA_APT },
    };
    g_autofree char *path = NULL;
    int fd = g_file_open_tmp("os-XXXXXX", &path, NULL);

    g_assert_cmpint(fd, >=, 0);
    g_close(fd, NULL);
    for (gsize i = 0; i < G_N_ELEMENTS(cases); i++) {
        g_assert_true(g_file_set_contents(path, cases[i].text, -1, NULL));
        g_assert_cmpint(nema_manager(path), ==, cases[i].pm);
    }
    g_remove(path);
}

static void check_updates(NemaManager pm, int code, const char *out, int status, guint count)
{
    g_autoptr(GPtrArray) lines = NULL;

    g_assert_cmpint(nema_parse_updates(pm, code, out, &lines), ==, status);
    g_assert_cmpuint(lines->len, ==, count);
}

static void test_updates(void)
{
    g_autoptr(GHashTable) seen = g_hash_table_new(g_str_hash, g_str_equal);
    g_autoptr(GPtrArray) updates = g_ptr_array_new();
    g_autofree char *text = NULL;

    check_updates(NEMA_APT, 0, "Inst a [1] (2)\nConf a\n", 0, 1);
    check_updates(NEMA_APT, 0, "", 2, 0);
    check_updates(NEMA_DNF, 100, "a.x86_64 2 updates\nObsoleting\nb 1 r\n", 0, 1);
    check_updates(NEMA_DNF, 1, "", 1, 0);
    check_updates(NEMA_PACMAN, 0, "a 1 -> 2\nb 1 -> 2\n", 0, 2);
    check_updates(NEMA_PACMAN, 2, "", 2, 0);

    g_assert_null(nema_update_notice(updates, seen, FALSE));
    g_hash_table_add(seen, (gpointer) "a 1");
    g_ptr_array_add(updates, (gpointer) "a 1");
    g_assert_null(nema_update_notice(updates, seen, FALSE));
    g_ptr_array_add(updates, (gpointer) "c 3");
    text = nema_update_notice(updates, seen, FALSE);
    g_assert_cmpstr(text, ==, "Updates available: 2");
}

static void test_run(void)
{
    const char *ok[] = { "sh", "-c", "echo out; echo err >&2; exit 3", NULL };
    const char *missing[] = { "/nonexistent/program", NULL };
    const char *slow[] = { "sleep", "30", NULL };
    g_autofree char *out = NULL;
    g_autofree char *err = NULL;

    g_assert_cmpint(nema_run(ok, 10, FALSE, &out, &err), ==, 3);
    g_assert_cmpstr(out, ==, "out\n");
    g_assert_cmpstr(err, ==, "err\n");
    g_assert_cmpint(nema_run(missing, 10, FALSE, NULL, NULL), ==, 127);
    g_assert_cmpint(nema_run(slow, 1, FALSE, NULL, NULL), ==, 127);
}

static void test_history(void)
{
    static const char *input[] = { "a", "b", "a", " \n\t", "", "c" };
    NemaHistory h;
    g_autofree char *label = NULL;
    g_autofree char *arabic = NULL;

    nema_history_init(&h, 2, 3);
    for (gsize i = 0; i < G_N_ELEMENTS(input); i++)
        nema_history_add(&h, input[i]);
    nema_history_add(&h, "too long");
    nema_history_add(&h, NULL);
    g_assert_cmpuint(g_queue_get_length(&h.items), ==, 2);
    g_assert_cmpstr(g_queue_peek_nth(&h.items, 0), ==, "c");
    g_assert_cmpstr(g_queue_peek_nth(&h.items, 1), ==, "a");
    nema_history_add(&h, g_queue_peek_nth(&h.items, 1)); /* re-adding its own item */
    g_assert_cmpstr(g_queue_peek_head(&h.items), ==, "a");
    nema_history_clear(&h);
    label = nema_history_label("  one \n\t two  ", 60);
    g_assert_cmpstr(label, ==, "one two");
    arabic = nema_history_label("مرحبا بكم", 3);
    g_assert_cmpstr(arabic, ==, "مرح");
}

static void test_a11y(void)
{
    g_assert_true(nema_a11y_same("1.30", "1.3"));
    g_assert_false(nema_a11y_same("1.0", "1.3"));
    g_assert_true(nema_a11y_same("Adwaita", "Adwaita"));
    g_assert_false(nema_a11y_same("", "48"));
    g_assert_cmpstr(nema_a11y_switches[2].settings[0].key, ==, "appearance.cursor.size");
}

static void test_geometry(void)
{
    const NemaRect area = { 0, 0, 1281, 701 };
    const NemaRect two[] = { { 0, 0, 1280, 800 }, { 1280, 0, 1280, 800 } };
    NemaRect l, r;
    int here;

    g_assert_true(nema_snap_rect("left", area, &l));
    g_assert_true(nema_snap_rect("right", area, &r));
    g_assert_cmpint(l.x + l.w, ==, r.x);
    g_assert_cmpint(r.x + r.w, ==, 1281);
    g_assert_false(nema_snap_rect("maximize", area, &l));
    g_assert_cmpstr(nema_zone_for(0, 400, two, 1, &here), ==, "left");
    g_assert_cmpstr(nema_zone_for(640, 0, two, 1, &here), ==, "maximize");
    g_assert_cmpstr(nema_zone_for(30, 799, two, 1, &here), ==, "bottomleft");
    g_assert_null(nema_zone_for(640, 400, two, 1, &here));
    g_assert_null(nema_zone_for(1279, 400, two, 2, &here));
    g_assert_null(nema_zone_for(1280, 400, two, 2, &here));
    g_assert_cmpstr(nema_zone_for(2559, 400, two, 2, &here), ==, "right");
}

static const char QUERY[] =
    "Screen 0: minimum 8 x 8, current 3840 x 1080\n"
    "eDP-1 connected primary 1920x1080+0+0 (normal left inverted) 344mm x 194mm\n"
    "   1920x1080     60.00*+  59.93\n"
    "HDMI-1 connected 1080x1920+-1080+-200 left (normal left) 527mm x 296mm\n"
    "   1920x1080     75.00*   60.00\n"
    "DP-1 disconnected (normal left inverted right x axis y axis)\n";

static void test_display(void)
{
    g_autoptr(GPtrArray) outputs = nema_parse_outputs(QUERY);
    g_autoptr(JsonObject) layout = nema_layout(outputs);
    g_autoptr(GPtrArray) args = NULL;
    g_autofree char *key = nema_outputs_key(outputs);
    g_autofree char *joined = NULL;
    static const char *const bad[] = { "axb", "10", "1x2x3", "", "999999999x0", "0x0\n" };

    g_assert_cmpstr(key, ==, "HDMI-1+eDP-1");
    args = nema_restore_args(outputs, layout);
    g_ptr_array_add(args, NULL);
    joined = g_strjoinv(" ", (char **)args->pdata);
    g_assert_nonnull(strstr(joined, "--output eDP-1 --mode 1920x1080 --rate 60.00 --pos 1080x200 --rotate normal --primary"));
    g_assert_nonnull(strstr(joined, "--output HDMI-1 --mode 1920x1080 --rate 75.00 --pos 0x0 --rotate left"));
    for (gsize i = 0; i < G_N_ELEMENTS(bad); i++) {
        g_autoptr(GPtrArray) none = NULL;

        json_object_set_string_member(json_object_get_object_member(layout, "eDP-1"), "pos", bad[i]);
        none = nema_restore_args(outputs, layout);
        g_assert_cmpuint(none->len, ==, 0);
    }
}

static void test_json_damage(void)
{
    g_autofree char *path = NULL;
    g_autofree char *deep = g_strnfill(100000, '[');
    const char *contents[] = { "{", "[]", "\xff\xfe", "", "/*\"*/[[[[", deep };
    int fd = g_file_open_tmp("js-XXXXXX", &path, NULL);

    g_close(fd, NULL);
    for (gsize i = 0; i < G_N_ELEMENTS(contents); i++) {
        g_autoptr(JsonObject) object = NULL;

        g_assert_true(g_file_set_contents(path, contents[i], -1, NULL));
        object = nema_json_load(path);
        g_assert_cmpuint(json_object_get_size(object), ==, 0);
    }
    g_remove(path);
}

static void test_network(void)
{
    g_autoptr(GPtrArray) wifi = nema_parse_wifi(
        ":40:WPA2:Home\n*:70:WPA2:Home\n:90::Cafe\\:1\n:50:WPA2:شبكتي\n:10:WPA2:");
    g_autoptr(GPtrArray) argv = nema_connect_argv("Home", TRUE);
    const NemaWifi *first, *second;

    g_assert_cmpuint(wifi->len, ==, 3);
    first = g_ptr_array_index(wifi, 0);
    second = g_ptr_array_index(wifi, 1);
    g_assert_cmpstr(first->ssid, ==, "Home");
    g_assert_cmpint((int)first->signal, ==, 70);
    g_assert_cmpstr(second->ssid, ==, "Cafe:1");
    g_assert_false(second->secure);
    g_assert_cmpstr(g_ptr_array_index(argv, 3), ==, "--ask");
    g_assert_true(nema_needs_password("Error: Secrets were required"));
}

static void test_run_input(void)
{
    const char *cat[] = { "cat", NULL };
    g_autofree char *out = NULL;

    g_assert_cmpint(nema_run_full(cat, "secret\n", 10, "C.UTF-8", &out, NULL), ==, 0);
    g_assert_cmpstr(out, ==, "secret\n");
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/i18n/format", test_format);
    g_test_add_func("/i18n/language", test_language);
    g_test_add_func("/i18n/translate", test_translate);
    g_test_add_func("/distro/manager", test_manager);
    g_test_add_func("/updates/parse-and-notice", test_updates);
    g_test_add_func("/common/run", test_run);
    g_test_add_func("/clipboard/history", test_history);
    g_test_add_func("/a11y/same", test_a11y);
    g_test_add_func("/common/run-input", test_run_input);
    g_test_add_func("/geometry/snap-and-zones", test_geometry);
    g_test_add_func("/display/restore", test_display);
    g_test_add_func("/json/damaged", test_json_damage);
    g_test_add_func("/network/parse", test_network);
    return g_test_run();
}
