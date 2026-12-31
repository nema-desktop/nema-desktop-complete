/* Behaviour of the tools that replaced Python files; every case comes from the tests they had.
 * Run with: make check (from the nema-core folder, after the programs are built). */
#include "nema-appmenu-logic.h"
#include "nema-autostart-logic.h"
#include "nema-software-logic.h"
#include "nema-taskmgr-logic.h"
#include "nema-words.h"
#include "nema-auth-logic.h"
#include "nema-automount-wanted.h"
#include "nema-common.h"
#include "nema-control-logic.h"
#include "nema-users-logic.h"
#include "nema-display-logic.h"
#include "nema-geometry.h"
#include "nema-idle-logic.h"
#include "nema-network-logic.h"

#include <glib/gstdio.h>
#include <signal.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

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

/* ------------------------------------------------------ control and users */

static void test_lid_and_keys(void)
{
    g_auto(GStrv) argv = nema_lid_argv("suspend", "ignore");
    g_autofree char *d = g_dir_make_tmp("control-XXXXXX", NULL);
    g_autofree char *path = g_build_filename(d, "idle.conf", NULL);
    g_autofree char *value = NULL, *text = NULL;

    g_assert_cmpstr(argv[5], ==, "suspend");
    g_assert_cmpstr(argv[6], ==, "ignore");
    g_assert_null(nema_lid_argv("x; rm -rf /", "lock"));
    g_assert_true(nema_set_key(path, "lock_seconds", "300"));
    g_assert_true(nema_set_key(path, "battery_lock_seconds", "120"));
    g_assert_true(nema_set_key(path, "battery_lock_seconds", "60"));
    value = nema_get_key(path, "battery_lock_seconds", "0");
    g_assert_cmpstr(value, ==, "60");
    g_assert_true(g_file_get_contents(path, &text, NULL, NULL));
    g_assert_cmpstr(text, ==, "lock_seconds=300\nbattery_lock_seconds=60\n");
}

static void test_typed_time(void)
{
    static const char *const good[][2] = {
        { "14:30", "14:30:00" }, { "  2026-12-22   14:30 ", "2026-12-22 14:30:00" }, { "2024-2-29", "2024-02-29" },
        { "٢٠٢٦-١٢-٢٢ ٧:٥:٩", "2026-12-22 07:05:09" },
    };
    static const char *const bad[] = { "", "25:00", "2026-02-29", "2026-13-01", "14:30; reboot", "2026-12-22T14:30" };

    for (gsize i = 0; i < G_N_ELEMENTS(good); i++) {
        g_autofree char *got = nema_parse_time(good[i][0]);

        g_assert_cmpstr(got, ==, good[i][1]);
    }
    for (gsize i = 0; i < G_N_ELEMENTS(bad); i++)
        g_assert_null(nema_parse_time(bad[i]));
}

static void test_users(void)
{
    g_autoptr(GPtrArray) users = nema_users_parse("root:x:0:0::/root:/bin/bash\nsma:x:1000:1000:S M:/home/sma:/bin/bash\n"
                                                  "kid:x:1001:1001::/home/kid:/bin/bash\n", "wheel:x:998:sma\n", "wheel");
    const NemaUser *first, *second;
    g_auto(GStrv) argv = NULL;
    g_autofree char *input = NULL;
    const char *error = NULL;

    g_assert_cmpuint(users->len, ==, 2);
    first = g_ptr_array_index(users, 0);
    second = g_ptr_array_index(users, 1);
    g_assert_true(strcmp(first->name, "sma") == 0 && strcmp(first->full, "S M") == 0 && first->admin);
    g_assert_true(strcmp(second->name, "kid") == 0 && *second->full == '\0' && !second->admin);
    g_assert_false(nema_user_may_change(users, "sma", "kid"));
    g_assert_true(nema_user_may_change(users, "kid", "sma"));
    argv = nema_user_add_argv("new", "p w", "New", FALSE, "wheel", FALSE, &input, &error);
    g_assert_nonnull(argv);
    g_assert_false(g_strv_contains((const char *const *)argv, "p w")); /* never on the command line */
    g_assert_cmpstr(input, ==, "new:p w\n");
    g_assert_null(nema_user_add_argv("-x", "p", "", FALSE, "wheel", FALSE, &input, &error));
    g_assert_null(nema_user_add_argv("ok", "a\nroot:b", "", FALSE, "wheel", FALSE, &input, &error));
    g_assert_nonnull(error);
}

/* -------------------------------------------- restarting the components */

static double fake_time;
static int spawned, exit_code;
static const char *refused;

static pid_t fake_spawn(const NemaComponent *comp, void *data, GError **error)
{
    (void)data;
    if (refused != NULL && strcmp(comp->id, refused) == 0) {
        g_set_error_literal(error, G_FILE_ERROR, G_FILE_ERROR_FAILED, "boom");
        return 0;
    }
    return 1000 + ++spawned;
}

static gboolean fake_ended(pid_t pid, void *data, int *code)
{
    (void)pid;
    (void)data;
    *code = exit_code;
    return TRUE;
}

static double fake_clock(void *data)
{
    (void)data;
    return fake_time;
}

static void fake_log(const char *text, void *data)
{
    (void)text;
    (void)data;
}

static NemaRunner *fake_runner(const NemaStep *step)
{
    const NemaHost host = { fake_spawn, fake_ended, fake_clock, fake_log, NULL };
    NemaRunner *r = nema_runner_new(&host);

    fake_time = 0;
    spawned = 0;
    nema_runner_add(r, step);
    return r;
}

static const NemaItem *first_item(const NemaRunner *r)
{
    return g_ptr_array_index(r->items, 0);
}

static void test_restarting(void)
{
    char *argv[] = { (char *)"svc", NULL }, *none[] = { NULL };
    NemaComponent comp = { .id = (char *)"svc", .argv = argv, .provides = none, .restart = TRUE };
    NemaStep step = { &comp, TRUE, (char *)"ok" };
    NemaRunner *r;
    g_autofree char *status = NULL;

    exit_code = 1;
    r = fake_runner(&step); /* crashes one second apart: given up */
    for (int i = 0; i < 10; i++) {
        fake_time += 1;
        nema_runner_tick(r);
    }
    g_assert_cmpint(spawned, ==, NEMA_RESTART_LIMIT);
    g_assert_cmpstr(first_item(r)->state, ==, "gave up");
    status = nema_runner_status(r);
    g_assert_nonnull(strstr(status, "gave up"));
    g_assert_nonnull(strstr(status, "\"restarts\" : 4"));
    nema_runner_free(r);

    r = fake_runner(&step); /* crashes far apart: restarted for ever */
    for (int i = 0; i < 12; i++) {
        fake_time += 100;
        nema_runner_tick(r);
    }
    g_assert_cmpint(spawned, ==, 13);
    g_assert_cmpstr(first_item(r)->state, ==, "running");
    nema_runner_free(r);

    comp.restart = FALSE;
    exit_code = 0;
    r = fake_runner(&step);
    nema_runner_tick(r);
    g_assert_cmpint(spawned, ==, 1);
    g_assert_cmpstr(first_item(r)->state, ==, "exited");
    nema_runner_free(r);

    refused = "svc";
    r = fake_runner(&step);
    g_assert_cmpstr(first_item(r)->state, ==, "failed");
    g_assert_cmpstr(first_item(r)->reason, ==, "boom");
    nema_runner_free(r);
    refused = NULL;
}

static void test_words(void)
{
    g_auto(GStrv) words = nema_exec_words("/usr/bin/foo --a \"b c\" %U %%x %i");
    g_autofree char *joined = g_strjoinv("|", words);
    const char *const odd[] = { "a b", "d'e", "", NULL };
    g_autofree char *line = nema_join_words(odd);
    g_auto(GStrv) back = nema_split_words(line);

    g_assert_cmpstr(joined, ==, "/usr/bin/foo|--a|b c|%x");
    g_assert_null(nema_exec_words("broken 'quote"));
    g_assert_cmpuint(g_strv_length(back), ==, 3);
    for (int i = 0; i < 3; i++)
        g_assert_cmpstr(back[i], ==, odd[i]);
}

/* ----------------------------------------------------------- task manager */

static void fake_process(const char *proc, int pid, const char *name, const char *argv0)
{
    g_autofree char *stat_name = g_strdup_printf("%d/stat", pid);
    g_autofree char *cmd_name = g_strdup_printf("%d/cmdline", pid);
    g_autofree char *text = g_strdup_printf("%d (%s) S 1 1 1 0 -1 4194304 100 0 0 0 30 12 0 0 20 0 1 0 5000 1000000 250\n",
                                            pid, name);

    g_free(put(proc, stat_name, text));
    g_free(put(proc, cmd_name, argv0));
}

static void test_processes(void)
{
    g_autofree char *d = g_dir_make_tmp("proc-XXXXXX", NULL);
    NemaProcess *p;
    g_autoptr(GHashTable) all = NULL;
    NemaProcess before = { .ticks = 100 }, now = { .ticks = 0 }, more = { .ticks = 500 };

    fake_process(d, 100, "Web Content (x) y", "Web Content (x) y");
    p = nema_process_read(d, 100);
    g_assert_cmpstr(p->name, ==, "Web Content (x) y");
    g_assert_cmpuint(p->ticks, ==, 42);
    g_assert_cmpint(p->rss, ==, 250 * sysconf(_SC_PAGE_SIZE));
    g_assert_cmpuint(p->uid, ==, getuid());
    nema_process_free(p);
    fake_process(d, 7, "firefox-bin-long", "/usr/lib/firefox/firefox-bin-longer-name");
    p = nema_process_read(d, 7);
    g_assert_cmpstr(p->name, ==, "firefox-bin-longer-name");
    nema_process_free(p);
    g_assert_null(nema_process_read(d, 999));
    g_free(put(d, "5/stat", "5 (broken"));
    g_assert_null(nema_process_read(d, 5));
    g_free(put(d, "self/stat", "x"));
    all = nema_processes_read(d);
    g_assert_cmpuint(g_hash_table_size(all), ==, 2);

    now.ticks = 100 + (guint64)sysconf(_SC_CLK_TCK);
    g_assert_cmpfloat_with_epsilon(nema_cpu_percent(&before, &now, 2.0), 50.0, 1e-9);
    g_assert_cmpfloat(nema_cpu_percent(NULL, &now, 2.0), ==, 0.0);
    g_assert_cmpfloat(nema_cpu_percent(&before, &now, 0), ==, 0.0);
    g_assert_cmpfloat(nema_cpu_percent(&more, &now, 2.0), ==, 0.0);
}

static void test_totals(void)
{
    static const struct { gint64 bytes; const char *text; } sizes[] = {
        { 512, "512 B" }, { 2048, "2.0 KB" }, { 5 * 1024 * 1024, "5.0 MB" }, { 3221225472LL, "3.0 GB" },
    };
    g_autofree char *d = g_dir_make_tmp("totals-XXXXXX", NULL);
    guint64 busy, total;
    gint64 used, memory;

    g_free(put(d, "stat", "cpu  100 0 100 700 100 0 0 0 0 0\ncpu0 1 1 1 1 1 1 1 1 1 1\n"));
    g_free(put(d, "meminfo", "MemTotal:       4000000 kB\nMemFree:         100000 kB\nMemAvailable:   1000000 kB\n"));
    nema_cpu_times(d, &busy, &total);
    g_assert_cmpuint(busy, ==, 200);
    g_assert_cmpuint(total, ==, 1000);
    nema_memory(d, &used, &memory);
    g_assert_cmpint(used, ==, 3000000LL * 1024);
    g_assert_cmpint(memory, ==, 4000000LL * 1024);
    nema_memory("/nonexistent", &used, &memory);
    g_assert_true(used == 0 && memory == 0);
    for (gsize i = 0; i < G_N_ELEMENTS(sizes); i++) {
        g_autofree char *text = nema_human(sizes[i].bytes);

        g_assert_cmpstr(text, ==, sizes[i].text);
    }
}

static void test_ending_tasks(void)
{
    static const int signals[] = { SIGTERM, SIGKILL };
    const int refused_pids[] = { 1, (int)getpid(), 0, -1 };

    for (int force = 0; force < 2; force++) {
        char *argv[] = { (char *)"sleep", (char *)"60", NULL };
        GPid pid = 0;
        int status = 0;

        g_assert_true(g_spawn_async(NULL, argv, NULL, G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_SEARCH_PATH, NULL, NULL,
                                    &pid, NULL));
        g_assert_true(nema_terminate(pid, force, NULL));
        g_assert_cmpint(waitpid(pid, &status, 0), ==, pid);
        g_assert_true(WIFSIGNALED(status) && WTERMSIG(status) == signals[force]);
    }
    for (gsize i = 0; i < G_N_ELEMENTS(refused_pids); i++) {
        g_assert_false(nema_terminate(refused_pids[i], FALSE, NULL));
        g_assert_false(nema_terminate(refused_pids[i], TRUE, NULL));
    }
}

/* --------------------------------------------------------------- software */

static char *joined(char **argv)
{
    char *text = argv != NULL ? g_strjoinv(" ", argv) : NULL;

    g_strfreev(argv);
    return text;
}

static void test_software(void)
{
    static const char *const bad[] = { "-Sy", "a b", "x;rm", "" };
    g_autoptr(GPtrArray) found = nema_parse_search("extra/vlc 3.0-1 [installed]\n    Player\nextra/gimp 3.0-1\n    Editor\n");
    g_autofree char *install = joined(nema_package_argv("install", "gtk3", NEMA_PACMAN));
    g_autofree char *apt_in = joined(nema_preview_argv("install", "vlc", NEMA_APT));
    g_autofree char *apt_out = joined(nema_preview_argv("remove", "vlc", NEMA_APT));
    g_autoptr(GPtrArray) apt = nema_planned("Reading...\nRemv sudo [1]\nRemv vlc:amd64 [3]\nConf x\n", NEMA_APT);
    g_autoptr(GPtrArray) dnf = nema_planned("Removing:\n vlc   x86_64  3.0-1.fc45  fedora  1 MiB\n"
                                            " sudo  x86_64  1.9  fedora  5 MiB\n", NEMA_DNF);
    g_autofree char *a = nema_blocked("remove", apt), *b = nema_blocked("remove", dnf), *c = nema_blocked("install", apt);
    const NemaPackage *first, *second;

    g_assert_cmpuint(found->len, ==, 2);
    first = g_ptr_array_index(found, 0);
    second = g_ptr_array_index(found, 1);
    g_assert_true(strcmp(first->name, "vlc") == 0 && first->installed && strcmp(first->description, "Player") == 0);
    g_assert_true(strcmp(second->name, "gimp") == 0 && !second->installed);
    g_assert_true(g_str_has_suffix(install, "-- gtk3"));
    for (gsize i = 0; i < G_N_ELEMENTS(bad); i++)
        g_assert_null(nema_package_argv("install", bad[i], NEMA_PACMAN));
    for (int i = 0; i < 2; i++) {
        g_autofree char *preview = joined(nema_preview_argv(i == 0 ? "install" : "remove", "vlc", NEMA_PACMAN));

        g_assert_true(g_str_has_prefix(preview, "pacman ") && strstr(preview, "--print") != NULL);
        g_assert_null(strstr(preview, "--noconfirm"));
        g_assert_true(g_str_has_suffix(preview, "-- vlc"));
    }
    g_assert_cmpstr(apt_in, ==, "apt-get -s install --no-remove -- vlc");
    g_assert_cmpstr(apt_out, ==, "apt-get -s remove -- vlc");
    g_assert_cmpstr(a, ==, "sudo");
    g_assert_cmpstr(b, ==, "sudo");
    g_assert_cmpstr(c, ==, "");
}

static char *fake_packages(const char *const *argv, void *data)
{
    (void)data;
    if (strcmp(argv[0], "dpkg-query") == 0) /* a real tab reaches the program */
        return g_strdup(strchr(argv[2], '\t') != NULL ? "ii \tvlc\t3.0\tPlayer\nrc \told\t1\tGone\n" : "");
    return g_strdup("vlc - Player\ngimp - Editor\n");
}

static void test_find(void)
{
    static const char *const names[] = { "vlc", "gimp", NULL };
    g_autoptr(GPtrArray) have = nema_find(NEMA_FIND_INSTALLED, NULL, NULL, NEMA_APT, fake_packages, NULL);
    g_autoptr(GPtrArray) featured = nema_find(NEMA_FIND_FEATURED, NULL, names, NEMA_APT, fake_packages, NULL);
    const NemaPackage *p;

    g_assert_cmpuint(have->len, ==, 1);
    p = g_ptr_array_index(have, 0);
    g_assert_true(strcmp(p->name, "vlc") == 0 && strcmp(p->version, "3.0") == 0 && p->installed);
    g_assert_cmpuint(featured->len, ==, 2);
    g_assert_true(((NemaPackage *)g_ptr_array_index(featured, 0))->installed);
    g_assert_false(((NemaPackage *)g_ptr_array_index(featured, 1))->installed);
}

static void test_resumed(void)
{
    double slept = 100.0;

    g_assert_false(nema_idle_resumed(&slept, 100.0));
    g_assert_false(nema_idle_resumed(&slept, 100.2));
    g_assert_true(nema_idle_resumed(&slept, 25300.0));
    g_assert_false(nema_idle_resumed(&slept, 25300.0));
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/appmenu/build", test_appmenu);
    g_test_add_func("/idle/inhibit", test_inhibit);
    g_test_add_func("/idle/conf", test_idle_conf);
    g_test_add_func("/idle/battery", test_battery);
    g_test_add_func("/idle/resumed", test_resumed);
    g_test_add_func("/auth/pick-uid", test_pick_uid);
    g_test_add_func("/automount/wanted", test_automount);
    g_test_add_func("/geometry/snap", test_snap);
    g_test_add_func("/network/active", test_network_active);
    g_test_add_func("/display/positions", test_display_positions);
    g_test_add_func("/display/program", test_display_program);
    g_test_add_func("/control/lid-and-keys", test_lid_and_keys);
    g_test_add_func("/control/time", test_typed_time);
    g_test_add_func("/users/rules", test_users);
    g_test_add_func("/autostart/restarting", test_restarting);
    g_test_add_func("/autostart/words", test_words);
    g_test_add_func("/taskmgr/processes", test_processes);
    g_test_add_func("/taskmgr/totals", test_totals);
    g_test_add_func("/taskmgr/ending", test_ending_tasks);
    g_test_add_func("/software/rules", test_software);
    g_test_add_func("/software/find", test_find);
    return g_test_run();
}
