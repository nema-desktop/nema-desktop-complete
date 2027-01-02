/* nema-hotcorners: run an action when the pointer reaches a screen corner.
 * [--socket ID | --daemon] */
#include "nema-common.h"
#include "nema-json.h"

#include <fcntl.h>
#include <gtk/gtk.h>
#include <gtk/gtkx.h>
#include <stdint.h>
#include <string.h>
#include <sys/file.h>

static const struct { const char *key, *ar, *en; } corners[] = {
    { "tl", "أعلى الشمال", "Top left" }, { "tr", "أعلى اليمين", "Top right" },
    { "bl", "أسفل الشمال", "Bottom left" }, { "br", "أسفل اليمين", "Bottom right" },
};

static const struct { const char *id, *ar, *en; const char *command[4]; } actions[] = {
    { "", "بدون", "Nothing", { NULL } },
    { "menu", "قائمة ابدأ", "Start menu", { "nema-start" } },
    { "desktop", "إظهار سطح المكتب", "Show desktop", { "wmctrl", "-k", "on" } },
    { "lock", "قفل الشاشة", "Lock screen", { "nema-lock" } },
    { "shot", "لقطة شاشة", "Screenshot", { "nema-screenshot" } },
    { "record", "تصوير فيديو", "Record screen", { "hel-recorder" } },
    { "emoji", "إيموجي", "Emoji", { "rofimoji" } },
    { "tasks", "مدير المهام", "Task manager", { "nema-taskmgr" } },
};

static char *conf_path;
static JsonObject *conf; /* what the window edits */

static void run_corner(const char *corner)
{
    g_autoptr(JsonObject) now = nema_json_load(conf_path);
    const char *chosen = nema_json_string(now, corner);

    for (gsize i = 0; chosen != NULL && i < G_N_ELEMENTS(actions); i++) {
        if (strcmp(actions[i].id, chosen) == 0 && actions[i].command[0] != NULL) {
            g_autofree char *found = g_find_program_in_path(actions[i].command[0]);

            if (found != NULL)
                nema_spawn_detached(actions[i].command);
        }
    }
}

static gboolean poll_pointer(gpointer data)
{
    static char last[3];
    GdkDisplay *display = gdk_display_get_default();
    GdkDevice *pointer = gdk_seat_get_pointer(gdk_display_get_default_seat(display));
    GdkRectangle g;
    char corner[3] = "";
    int x = 0, y = 0;
    char h, v;

    (void)data;
    gdk_device_get_position(pointer, NULL, &x, &y);
    gdk_monitor_get_geometry(gdk_display_get_monitor_at_point(display, x, y), &g);
    h = x <= g.x + 1 ? 'l' : x >= g.x + g.width - 2 ? 'r' : '\0';
    v = y <= g.y + 1 ? 't' : y >= g.y + g.height - 2 ? 'b' : '\0';
    if (h && v) {
        corner[0] = v;
        corner[1] = h;
        if (strcmp(corner, last) != 0)
            run_corner(corner);
    }
    memcpy(last, corner, sizeof last);
    return G_SOURCE_CONTINUE;
}

static int run_daemon(void)
{
    g_autofree char *path = g_build_filename(g_get_user_runtime_dir(), "nema-hotcorners.lock", NULL);
    int fd = open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0600);

    if (fd < 0 || flock(fd, LOCK_EX | LOCK_NB) != 0)
        return 0; /* already running */
    g_timeout_add(150, poll_pointer, NULL);
    g_main_loop_run(g_main_loop_new(NULL, FALSE));
    return 0;
}

static void changed(GtkComboBox *box, gpointer corner)
{
    const char *id = gtk_combo_box_get_active_id(box);

    json_object_set_string_member(conf, corner, id != NULL ? id : "");
    (void)nema_json_save(conf_path, conf);
}

int main(int argc, char **argv)
{
    gboolean ar, daemon = FALSE;
    guint64 socket_id = 0;
    GtkWidget *win, *grid;
    g_autofree char *self = NULL;

    gtk_init(&argc, &argv);
    ar = nema_lang_is_arabic();
    conf_path = g_build_filename(g_get_user_config_dir(), "nema", "hotcorners.json", NULL);
    for (int i = 1; i < argc; i++)
        daemon = daemon || strcmp(argv[i], "--daemon") == 0;
    if (daemon)
        return run_daemon();
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--socket") != 0)
            continue;
        if (i + 1 >= argc || !g_ascii_string_to_unsigned(argv[i + 1], 10, 1, G_MAXUINT32, &socket_id, NULL)) {
            g_printerr("nema-hotcorners: --socket needs a window id\n");
            return 1;
        }
        break;
    }
    if (socket_id != 0) {
        win = gtk_plug_new((Window)socket_id);
    } else {
        win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
        gtk_window_set_title(GTK_WINDOW(win), ar ? "الزوايا النشطة" : "Hot corners");
    }
    grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 12);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
    g_object_set(grid, "margin", 24, NULL);
    conf = nema_json_load(conf_path);

    for (gsize row = 0; row < G_N_ELEMENTS(corners); row++) {
        GtkWidget *box = gtk_combo_box_text_new();
        GtkWidget *label = gtk_label_new(ar ? corners[row].ar : corners[row].en);
        const char *current = nema_json_string(conf, corners[row].key);

        for (gsize i = 0; i < G_N_ELEMENTS(actions); i++)
            gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(box), actions[i].id, ar ? actions[i].ar : actions[i].en);
        gtk_combo_box_set_active_id(GTK_COMBO_BOX(box), current != NULL ? current : "");
        g_signal_connect(box, "changed", G_CALLBACK(changed), (gpointer)(uintptr_t)corners[row].key);
        gtk_label_set_xalign(GTK_LABEL(label), 0);
        gtk_grid_attach(GTK_GRID(grid), label, 0, (int)row, 1, 1);
        gtk_grid_attach(GTK_GRID(grid), box, 1, (int)row, 1, 1);
    }
    gtk_container_add(GTK_CONTAINER(win), grid);
    g_signal_connect(win, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    gtk_widget_show_all(win);
    self = nema_sibling("nema-hotcorners");
    {
        const char *command[] = { self, "--daemon", NULL };

        nema_spawn_detached(command);
    }
    gtk_main();
    return 0;
}
