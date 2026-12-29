/* Behaviour of the tools that replaced Python files; every case comes from the tests they had.
 * Run with: make check (from the nema-core folder, after the programs are built). */
#include "nema-appmenu-logic.h"
#include "nema-auth-logic.h"
#include "nema-automount-wanted.h"
#include "nema-common.h"
#include "nema-display-logic.h"
#include "nema-geometry.h"
#include "nema-idle-logic.h"
#include "nema-network-logic.h"

#include <glib/gstdio.h>
#include <string.h>

/* ---------------------------------------------------------------- helpers */

static char *put(const char *dir, const char *name, const char *text)
{
    char *path = g_build_filename(dir, name, NULL);
    g_autofree char *parent = g_path_get_dirname(path);

    g_assert_cmpint(g_mkdir_with_parents(parent, 0700), ==, 0);
    g_assert_true(g_file_set_contents(path, text, -1, NULL));
    return path;
}

/* ---------------------------------------------------------------- appmenu */

static void desktop_file(const char *base, const char *file, const char *extra)
{
    g_autofree char *rel = g_build_filename("applications", file, NULL);
    /* later lines win, so extra can override the defaults */
    g_autofree char *text = g_strconcat("[Desktop Entry]\nType=Application\nName=App\nExec=app\nCategories=Utility;\n",
                                        extra, NULL);
    g_free(put(base, rel, text));
}

static char *menu_of(const char *home, const char *system, const char *lang)
{
    g_setenv("XDG_DATA_HOME", home, TRUE);
    g_setenv("XDG_DATA_DIRS", system, TRUE);
    g_setenv("LANG", lang, TRUE);
    g_unsetenv("LC_ALL");
    g_unsetenv("LC_MESSAGES");
    g_unsetenv("XDG_CURRENT_DESKTOP");
    return nema_appmenu_build();
}

static void test_appmenu(void)
{
    g_autofree char *d = g_dir_make_tmp("menu-XXXXXX", NULL);
    g_autofree char *mine = g_dir_make_tmp("menu-XXXXXX", NULL);
    g_autofree char *empty = g_dir_make_tmp("menu-XXXXXX", NULL);
    g_autofree char *none = menu_of(empty, empty, "en_US.UTF-8");
    g_autofree char *out = NULL, *arabic = NULL, *both = NULL;

    g_assert_cmpstr(none, ==, "");
    desktop_file(d, "gimp.desktop", "Name=GIMP\nExec=gimp-2.10 %U\nIcon=gimp\nCategories=Graphics;GTK;\n");
    desktop_file(d, "calc.desktop", "Name=Calculator\nExec=calc\n");
    desktop_file(d, "weird.desktop", "Name=Weird\nCategories=X-Unknown;\n");
    desktop_file(d, "a.desktop", "Name=NoDisplay\nNoDisplay=true\n");
    desktop_file(d, "b.desktop", "Name=Hidden\nHidden=true\n");
    desktop_file(d, "c.desktop", "Name=Foreign only\nOnlyShowIn=Other;\n");
    desktop_file(d, "d.desktop", "Name=Not here\nNotShowIn=Nema;\n");
    desktop_file(d, "e.desktop", "Name=Missing\nTryExec=/no/such/program\n");
    desktop_file(d, "f.desktop", "Name=Link\nType=Link\n");
    desktop_file(d, "t.desktop", "Name=Htop\nExec=htop\nTerminal=true\n");
    desktop_file(d, "x.desktop", "Name=Say \"hi\"\nName[ar]=تطبيق\n");
    out = menu_of(empty, d, "en_US.UTF-8");
    g_assert_nonnull(strstr(out, "menu \"Graphics\" applications-graphics {\n    prog \"GIMP\" gimp gimp-2.10\n}"));
    g_assert_nonnull(strstr(out, "prog \"Calculator\" application-x-executable calc\n"));
    g_assert_nonnull(strstr(out, "nema-open terminal -e htop"));
    g_assert_nonnull(strstr(out, "prog \"Say 'hi'\""));
    g_assert_true(g_str_has_suffix(out, "prog \"Weird\" application-x-executable app\n}\n")); /* Other is last */
    {
        static const char *const hidden[] = { "NoDisplay\"", "Hidden\"", "Foreign only", "Not here", "Missing", "\"Link\"" };

        for (gsize i = 0; i < G_N_ELEMENTS(hidden); i++)
            g_assert_null(strstr(out, hidden[i]));
    }
    arabic = menu_of(empty, d, "ar_EG.UTF-8");
    g_assert_nonnull(strstr(arabic, "prog \"تطبيق\""));

    desktop_file(mine, "same.desktop", "Name=Mine\n");
    desktop_file(d, "same.desktop", "Name=Theirs\n");
    both = menu_of(mine, d, "C");
    g_assert_nonnull(strstr(both, "Mine"));
    g_assert_null(strstr(both, "Theirs"));
}

/* ------------------------------------------------------------------- idle */

static const char *gdbus_reply, *window_class, *root_reply, *state_reply;

static char *fake_output(const char *const *argv)
{
    if (strcmp(argv[0], "gdbus") == 0)
        return g_strdup(gdbus_reply);
    if (strcmp(argv[0], "env") == 0)
        return g_strdup("Corked: no\n");
    if (strcmp(argv[1], "-root") == 0)
        return g_strdup(root_reply);
    return g_strdup(strcmp(argv[3], "WM_CLASS") == 0 ? window_class : state_reply);
}

static gboolean inhibited(const char *gdbus, const char *root, const char *cls, const char *state)
{
    gdbus_reply = gdbus;
    root_reply = root;
    window_class = cls;
    state_reply = state;
    return nema_idle_inhibited(fake_output);
}

static void test_inhibit(void)
{
    const char *front = "_NET_ACTIVE_WINDOW(WINDOW): window id # 0x1a\n";

    g_assert_true(inhibited("(true,)", "", "", ""));
    g_assert_true(inhibited("", front, "", "_NET_WM_STATE_FULLSCREEN"));
    g_assert_false(inhibited("", "", "", ""));
    /* music in a browser does not hold the lock when the ScreenSaver service is there */
    g_assert_false(inhibited("(false,)", front, "\"x\", \"firefox\"", ""));
    g_assert_true(inhibited("", front, "\"x\", \"firefox\"", ""));
    g_assert_true(inhibited("(false,)", front, "\"x\", \"mpv\"", ""));
}

static void test_idle_conf(void)
{
    g_autofree char *d = g_dir_make_tmp("idle-XXXXXX", NULL);
    g_autofree char *missing = g_build_filename(d, "no", NULL);
    NemaIdleConf c = nema_idle_read_conf(missing);
    g_autofree char *path = NULL;

    g_assert_true(c.lock_seconds == 600 && c.blank_seconds == 900 && c.battery_lock_seconds == 0);
    path = put(d, "idle.conf", "# c\nlock_seconds = 120\nblank_seconds=\"30\"\nbogus=1\n");
    c = nema_idle_read_conf(path);
    g_assert_true(c.lock_seconds == 120 && c.blank_seconds == 30);
    g_free(put(d, "idle.conf", "lock_seconds=abc\nblank_seconds=0\n"));
    c = nema_idle_read_conf(path);
    g_assert_true(c.lock_seconds == 600 && c.blank_seconds == 0);
}

static void test_battery(void)
{
    g_autofree char *d = g_dir_make_tmp("bat-XXXXXX", NULL);

    g_free(put(d, "BAT0/status", "Discharging\n"));
    g_assert_true(nema_on_battery(d));
    g_free(put(d, "BAT0/status", "Charging\n"));
    g_assert_false(nema_on_battery(d));
    g_assert_false(nema_on_battery("/nonexistent"));
}

/* ------------------------------------------------------------------- auth */

static void test_pick_uid(void)
{
    g_autoptr(GVariant) ids = g_variant_ref_sink(g_variant_new_parsed(
        "[('unix-user', {'uid': <uint32 0>}), ('unix-user', {'uid': <uint32 1000>})]"));
    g_autoptr(GVariant) group = g_variant_ref_sink(g_variant_new_parsed("[('unix-group', {'gid': <uint32 998>})]"));
    guint32 uid = 77;

    g_assert_true(nema_pick_uid(ids, 1000, &uid));
    g_assert_cmpuint(uid, ==, 1000);
    g_assert_true(nema_pick_uid(ids, 1001, &uid));
    g_assert_cmpuint(uid, ==, 0);
    g_assert_false(nema_pick_uid(group, 1000, &uid));
}

/* -------------------------------------------------------------- automount */

typedef struct {
    GObject parent;
} FakeVolume;
typedef GObjectClass FakeVolumeClass;
typedef struct {
    GObject parent;
} FakeDrive;
typedef GObjectClass FakeDriveClass;

static gboolean has_drive = TRUE, removable = TRUE;

static GMount *no_mount(GVolume *v) { (void)v; return NULL; }
static gboolean yes_volume(GVolume *v) { (void)v; return TRUE; }
static gboolean is_removable(GDrive *d) { (void)d; return removable; }
static GDrive *drive_of(GVolume *v);

static void volume_iface(GVolumeIface *i)
{
    i->get_mount = no_mount;
    i->can_mount = yes_volume;
    i->should_automount = yes_volume;
    i->get_drive = drive_of;
}

static void drive_iface(GDriveIface *i)
{
    i->is_removable = is_removable;
    i->is_media_removable = is_removable;
}

GType fake_volume_get_type(void);
GType fake_drive_get_type(void);
G_DEFINE_TYPE_WITH_CODE(FakeVolume, fake_volume, G_TYPE_OBJECT, G_IMPLEMENT_INTERFACE(G_TYPE_VOLUME, volume_iface))
G_DEFINE_TYPE_WITH_CODE(FakeDrive, fake_drive, G_TYPE_OBJECT, G_IMPLEMENT_INTERFACE(G_TYPE_DRIVE, drive_iface))
static void fake_volume_init(FakeVolume *v) { (void)v; }
static void fake_drive_init(FakeDrive *d) { (void)d; }
static void fake_volume_class_init(FakeVolumeClass *c) { (void)c; }
static void fake_drive_class_init(FakeDriveClass *c) { (void)c; }

static GDrive *drive_of(GVolume *v)
{
    (void)v;
    return has_drive ? G_DRIVE(g_object_new(fake_drive_get_type(), NULL)) : NULL;
}

static void test_automount(void)
{
    g_autoptr(GObject) volume = g_object_new(fake_volume_get_type(), NULL);

    g_assert_true(nema_volume_wanted(G_VOLUME(volume)));
    removable = FALSE;
    g_assert_false(nema_volume_wanted(G_VOLUME(volume)));
    has_drive = FALSE;
    g_assert_false(nema_volume_wanted(G_VOLUME(volume)));
}

/* -------------------------------------------------- geometry and network */

static void assert_rect(const char *action, NemaRect area, int x, int y, int w, int h)
{
    NemaRect r;

    g_assert_true(nema_snap_rect(action, area, &r));
    g_assert_cmpint(r.x, ==, x);
    g_assert_cmpint(r.y, ==, y);
    g_assert_cmpint(r.w, ==, w);
    g_assert_cmpint(r.h, ==, h);
}

static void test_snap(void)
{
    const NemaRect area = { 0, 0, 1280, 700 }, odd = { 10, 20, 1001, 701 }, big = { 100, 0, 1500, 800 };
    const NemaRect work = { 0, 0, 3200, 1040 }, window = { 2000, 100, 500, 400 };
    const NemaRect one[] = { { 0, 0, 1920, 1080 } };
    g_autoptr(GArray) monitors = nema_parse_monitors("Screen 0: x\nHDMI-1 connected primary 1920x1080+0+0 (n)\n"
                                                     "DP-1 connected 1280x1024+1920+0 (n)\nVGA-1 disconnected (n)\n");
    NemaRect left, right, clipped, r;
    int here;

    assert_rect("left", area, 0, 0, 640, 700);
    assert_rect("right", area, 640, 0, 640, 700);
    assert_rect("top", area, 0, 0, 1280, 350);
    assert_rect("topleft", area, 0, 0, 640, 350);
    assert_rect("bottomright", area, 640, 350, 640, 350);
    g_assert_true(nema_snap_rect("left", odd, &left));
    g_assert_true(nema_snap_rect("right", odd, &right));
    g_assert_cmpint(left.w + right.w, ==, 1001);
    g_assert_cmpint(right.x, ==, left.x + left.w);
    for (int i = 0; nema_snap_actions[i] != NULL; i++) {
        const char *a = nema_snap_actions[i];

        if (strcmp(a, "maximize") && strcmp(a, "restore") && strcmp(a, "next-monitor") && strcmp(a, "prev-monitor")) {
            g_assert_true(nema_snap_rect(a, big, &r));
            g_assert_true(r.w > 0 && r.h > 0);
        }
    }
    g_assert_cmpuint(monitors->len, ==, 2);
    clipped = nema_intersect(g_array_index(monitors, NemaRect, 0), work);
    g_assert_cmpint(clipped.h, ==, 1040);
    g_assert_cmpuint(nema_pick_monitor((const NemaRect *)(const void *)monitors->data, 2, window), ==, 1);
    /* the corner zone is an arm of 90 pixels along each edge; the edge zone is 6 pixels deep */
    g_assert_cmpstr(nema_zone_for(0, 89, one, 1, &here), ==, "topleft");
    g_assert_cmpstr(nema_zone_for(0, 90, one, 1, &here), ==, "left");
    g_assert_cmpstr(nema_zone_for(89, 0, one, 1, &here), ==, "topleft");
    g_assert_cmpstr(nema_zone_for(90, 0, one, 1, &here), ==, "maximize");
    g_assert_cmpstr(nema_zone_for(0, 990, one, 1, &here), ==, "bottomleft");
    g_assert_null(nema_zone_for(6, 500, one, 1, &here));
    g_assert_null(nema_zone_for(500, 6, one, 1, &here));
    g_assert_null(nema_zone_for(960, 1079, one, 1, &here)); /* the bottom edge is the panel */
    g_assert_null(nema_zone_for(-5, 500, one, 1, &here));
}

static void test_network_active(void)
{
    g_autoptr(GPtrArray) wired = NULL, wifi = NULL;
    g_autoptr(GPtrArray) open = nema_connect_argv("Home", FALSE);
    const NemaLink *link;

    nema_parse_active("u1:802-3-ethernet:eth0:Wired\nu2:802-11-wireless:wlan0:Home\nu3:loopback:lo:lo", &wired, &wifi);
    g_assert_cmpuint(wired->len, ==, 1);
    g_assert_cmpuint(wifi->len, ==, 1);
    link = g_ptr_array_index(wired, 0);
    g_assert_cmpstr(link->uuid, ==, "u1");
    g_assert_cmpstr(link->name, ==, "Wired");
    link = g_ptr_array_index(wifi, 0);
    g_assert_cmpstr(link->uuid, ==, "u2");
    g_assert_cmpstr(link->name, ==, "wlan0");
    for (guint i = 0; i < open->len && g_ptr_array_index(open, i) != NULL; i++)
        g_assert_cmpstr(g_ptr_array_index(open, i), !=, "--ask");
}

/* ------------------------------------------- the nema-display program */

#define QUERY_TEXT                                                                                       \
    "Screen 0: minimum 8 x 8, current 3000 x 1920, maximum 32767 x 32767\n"                               \
    "eDP-1 connected primary 1920x1080+0+0 (normal left inverted right x axis y axis) 344mm x 193mm\n"    \
    "   1920x1080     60.00*+  48.00\n   1280x720      60.00\n"                                           \
    "HDMI-1 connected 1080x1920+1920+0 left (normal left inverted right x axis y axis) 527mm x 296mm\n"   \
    "   1920x1080     60.00 +  75.00*\n"                                                                  \
    "DP-1 disconnected (normal left inverted right x axis y axis)\n"

static int display(const char *verb)
{
    const char *argv[] = { "build/bin/nema-display", verb, NULL };

    return nema_run(argv, 30, FALSE, NULL, NULL);
}

static void test_display_program(void)
{
    static const char *const damaged[] = {
        "\xff\xfe", "{", "[]", "{\"HDMI-1+eDP-1\": 7}", "{\"HDMI-1+eDP-1\": {\"eDP-1\": null}}",
        "{\"HDMI-1+eDP-1\": {\"eDP-1\": {\"active\": true, \"mode\": \"1920x1080\", \"pos\": \"axb\"}}}",
    };
    g_autofree char *d = g_dir_make_tmp("display-XXXXXX", NULL);
    g_autofree char *log = g_build_filename(d, "log", NULL);
    g_autofree char *query = put(d, "query", QUERY_TEXT);
    g_autofree char *script = g_strdup_printf("#!/bin/sh\necho \"$*\" >>'%s'\n[ \"$1\" = --query ] && cat '%s'\nexit 0\n",
                                              log, query);
    g_autofree char *fake = put(d, "bin/xrandr", script);
    g_autofree char *path = g_strdup_printf("%s/bin:%s", d, g_getenv("PATH"));
    g_autofree char *config = g_build_filename(d, "config", NULL);
    g_autofree char *layouts = g_build_filename(config, "nema", "displays.json", NULL);
    g_autofree char *old_path = g_strdup(g_getenv("PATH"));
    g_autofree char *calls = NULL;

    g_assert_cmpint(g_chmod(fake, 0755), ==, 0);
    g_setenv("PATH", path, TRUE);
    g_setenv("XDG_CONFIG_HOME", config, TRUE);

    g_assert_cmpint(display("restore"), ==, 0); /* nothing saved: only the query */
    g_assert_true(g_file_get_contents(log, &calls, NULL, NULL));
    g_assert_cmpstr(calls, ==, "--query\n");
    g_assert_cmpint(display("save"), ==, 0);
    g_assert_true(g_file_test(layouts, G_FILE_TEST_EXISTS));
    g_remove(log);
    g_assert_cmpint(display("restore"), ==, 0);
    g_clear_pointer(&calls, g_free);
    g_assert_true(g_file_get_contents(log, &calls, NULL, NULL));
    g_assert_nonnull(strstr(calls, "--output eDP-1 --mode 1920x1080 --rate 60.00 --pos 0x0 --rotate normal --primary"));
    g_assert_nonnull(strstr(calls, "--output HDMI-1 --mode 1920x1080 --rate 75.00 --pos 1920x0 --rotate left"));
    g_assert_null(strstr(calls, "--off"));

    for (gsize i = 0; i < G_N_ELEMENTS(damaged); i++) {
        g_assert_true(g_file_set_contents(layouts, damaged[i], -1, NULL));
        g_remove(log);
        g_assert_cmpint(display("restore"), ==, 0);
        g_clear_pointer(&calls, g_free);
        g_assert_true(g_file_get_contents(log, &calls, NULL, NULL));
        g_assert_cmpstr(calls, ==, "--query\n"); /* the screens are left alone */
    }
    g_setenv("PATH", old_path, TRUE);
}

static void test_display_positions(void)
{
    static const char *const places[] = { "+-1080+-200", "-1080-200" };
    g_autoptr(GString) unreadable = g_string_new(QUERY_TEXT);

    for (gsize i = 0; i < G_N_ELEMENTS(places); i++) {
        g_autoptr(GString) text = g_string_new(QUERY_TEXT);
        g_autofree char *place = g_strconcat(places[i], " left", NULL);
        g_autoptr(GPtrArray) outputs = NULL, args = NULL;
        g_autoptr(JsonObject) layout = NULL;
        g_autofree char *joined = NULL;

        g_string_replace(text, "+1920+0 left", place, 0);
        outputs = nema_parse_outputs(text->str);
        layout = nema_layout(outputs);
        args = nema_restore_args(outputs, layout);
        g_ptr_array_add(args, NULL);
        joined = g_strjoinv(" ", (char **)args->pdata);
        g_assert_null(strstr(joined, "--off"));
        g_assert_nonnull(strstr(joined, "--pos 0x0 --rotate left"));
        g_assert_nonnull(strstr(joined, "--pos 1080x200 --rotate normal --primary"));
    }
    g_string_replace(unreadable, "+1920+0 left", "+?+0 left", 0);
    {
        g_autoptr(GPtrArray) outputs = nema_parse_outputs(unreadable->str);

        g_assert_cmpuint(outputs->len, ==, 0); /* never saved as "off" */
    }
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/appmenu/build", test_appmenu);
    g_test_add_func("/idle/inhibit", test_inhibit);
    g_test_add_func("/idle/conf", test_idle_conf);
    g_test_add_func("/idle/battery", test_battery);
    g_test_add_func("/auth/pick-uid", test_pick_uid);
    g_test_add_func("/automount/wanted", test_automount);
    g_test_add_func("/geometry/snap", test_snap);
    g_test_add_func("/network/active", test_network_active);
    g_test_add_func("/display/positions", test_display_positions);
    g_test_add_func("/display/program", test_display_program);
    return g_test_run();
}
