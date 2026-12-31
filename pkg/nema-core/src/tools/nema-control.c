/* nema-control: power, date and time, lid, and device tools in one window. */
#include "nema-common.h"
#include "nema-control-logic.h"
#include "nema-distro.h"

#include <gtk/gtk.h>
#include <gtk/gtkx.h>
#include <string.h>

typedef struct {
    const char *ar, *en, *program;
} Tool;

static const Tool TOOLS[] = {
    { "الشبكة", "Network", "nm-connection-editor" },
    { "البلوتوث", "Bluetooth", "blueman-manager" },
    { "الطابعات", "Printers", "system-config-printer" },
    { "كل الإعدادات", "All settings", "nema-settings" },
    { "قارئ الشاشة", "Screen reader", "orca" },
    { "لوحة مفاتيح على الشاشة", "On-screen keyboard", "onboard" },
};

static gboolean arabic;
static GtkWidget *window, *grid, *lock_spin, *lid_battery, *lid_mains, *ntp_switch, *time_entry;
static int rows;

static const char *t(const char *ar, const char *en)
{
    return arabic ? ar : en;
}

static gboolean has_program(const char *name)
{
    g_autofree char *path = g_find_program_in_path(name);

    return path != NULL;
}

static char *output(const char *const *argv)
{
    char *out = NULL;

    nema_run(argv, 5, FALSE, &out, NULL);
    return g_strstrip(out);
}

static void error(const char *text)
{
    GtkWidget *dialog = gtk_message_dialog_new(GTK_IS_WINDOW(window) ? GTK_WINDOW(window) : NULL, GTK_DIALOG_MODAL,
                                               GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "%s", text);

    gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
}

/* ------------------------------------------- commands, in a thread */

static gboolean show_problem(gpointer data)
{
    error(data);
    return G_SOURCE_REMOVE;
}

static gpointer command_thread(gpointer data)
{
    char **argv = data;
    char *err = NULL;
    int code = nema_run((const char *const *)argv, 120, FALSE, NULL, &err);

    if (code != 0)
        g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, show_problem,
                        g_strdup(*g_strstrip(err) != '\0' ? err : argv[0]), g_free);
    g_free(err);
    g_strfreev(argv);
    return NULL;
}

/* takes argv */
static void run(char **argv)
{
    g_thread_unref(g_thread_new("command", command_thread, argv));
}

static void run_args(const char *a, const char *b, const char *c)
{
    const char *const argv[] = { a, b, c, NULL };

    run(g_strdupv((char **)argv));
}

/* ------------------------------------------------------------ rows */

static void add_row(const char *text, GtkWidget *widget)
{
    GtkWidget *label = gtk_label_new(text);

    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_grid_attach(GTK_GRID(grid), label, 0, rows, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), widget, 1, rows, 1, 1);
    rows++;
}

static GtkWidget *button(const char *text, GCallback callback, gconstpointer data)
{
    GtkWidget *widget = gtk_button_new_with_label(text);

    g_signal_connect(widget, "clicked", callback, (gpointer)data);
    return widget;
}

static GtkWidget *combo(const char *const *values, const char *active)
{
    GtkWidget *widget = gtk_combo_box_text_new();

    for (gsize i = 0; values[i] != NULL; i++)
        gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(widget), values[i], values[i]);
    if (active != NULL && *active != '\0')
        gtk_combo_box_set_active_id(GTK_COMBO_BOX(widget), active);
    return widget;
}

static char *idle_path(void)
{
    g_autofree char *base = nema_config_home();

    return g_build_filename(base, "nema", "idle.conf", NULL);
}

static void profile_changed(GtkComboBox *box, gpointer data)
{
    (void)data;
    run_args("powerprofilesctl", "set", gtk_combo_box_get_active_id(box));
}

static void zone_changed(GtkComboBox *box, gpointer data)
{
    (void)data;
    run_args("timedatectl", "set-timezone", gtk_combo_box_get_active_id(box));
}

static void ntp_changed(GObject *widget, GParamSpec *spec, gpointer data)
{
    (void)spec;
    (void)data;
    run_args("timedatectl", "set-ntp", gtk_switch_get_active(GTK_SWITCH(widget)) ? "true" : "false");
}

static void save_lock(GtkButton *b, gpointer data)
{
    g_autofree char *path = idle_path();
    g_autofree char *seconds = g_strdup_printf("%d", gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(lock_spin)) * 60);

    (void)b;
    (void)data;
    if (!nema_set_key(path, "battery_lock_seconds", seconds))
        error(path);
}

static void apply_lid(GtkButton *b, gpointer data)
{
    char **argv = nema_lid_argv(gtk_combo_box_get_active_id(GTK_COMBO_BOX(lid_battery)),
                                gtk_combo_box_get_active_id(GTK_COMBO_BOX(lid_mains)));

    (void)b;
    (void)data;
    if (argv != NULL)
        run(argv);
}

static void change_time(GtkButton *b, gpointer data)
{
    g_autofree char *value = nema_parse_time(gtk_entry_get_text(GTK_ENTRY(time_entry)));

    (void)b;
    (void)data;
    if (value == NULL)
        error(t("اكتب الوقت هكذا: 2026-12-22 14:30 أو 14:30 فقط", "Type the time like this: 2026-12-22 14:30, or just 14:30"));
    else if (gtk_switch_get_active(GTK_SWITCH(ntp_switch)))
        error(t("أوقف «ضبط الوقت تلقائياً» أولاً ثم غيّر الوقت", "Turn off “Set time automatically” first, then change the time"));
    else
        run_args("timedatectl", "set-time", value);
}

/* commands that need to talk to the user run in a terminal that stays open */
static void update_system(GtkButton *b, gpointer data)
{
    NemaManager pm = nema_manager("/etc/os-release");
    const char *command = pm == NEMA_APT   ? "sudo apt update && sudo apt upgrade"
                          : pm == NEMA_DNF ? "sudo dnf upgrade --refresh"
                                           : "sudo pacman -Syu";
    const char *const argv[] = { "xterm", "-hold", "-e", "sh", "-c", command, NULL };

    (void)b;
    (void)data;
    nema_spawn_detached(argv);
}

static void change_password(GtkButton *b, gpointer data)
{
    const char *const argv[] = { "xterm", "-hold", "-e", "passwd", NULL };

    (void)b;
    (void)data;
    nema_spawn_detached(argv);
}

static void open_tool(GtkButton *b, gpointer data)
{
    const char *const argv[] = { ((const Tool *)data)->program, NULL };

    (void)b;
    nema_spawn_detached(argv);
}

int main(int argc, char **argv)
{
    static const char *const profiles[] = { "power-saver", "balanced", "performance", NULL };
    static const char *const list_zones[] = { "timedatectl", "list-timezones", NULL };
    static const char *const show_zone[] = { "timedatectl", "show", "-p", "Timezone", "--value", NULL };
    static const char *const show_ntp[] = { "timedatectl", "show", "-p", "NTP", "--value", NULL };
    static const char conf[] = "/etc/systemd/logind.conf.d/50-nema.conf"; /* what this window saved before */
    GtkWidget *scroll, *zone;
    guint64 socket = 0;

    for (int i = 1; i + 1 < argc; i++)
        if (strcmp(argv[i], "--socket") == 0)
            socket = g_ascii_strtoull(argv[i + 1], NULL, 10);
    if (!gtk_init_check(&argc, &argv))
        return 1;
    arabic = nema_lang_is_arabic();
    if (socket != 0) { /* a page inside Nema Settings */
        window = gtk_plug_new((Window)socket);
    } else {
        window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
        gtk_window_set_title(GTK_WINDOW(window), t("الطاقة والوقت والأجهزة", "Power, time and devices"));
    }
    gtk_container_set_border_width(GTK_CONTAINER(window), 16);
    grid = gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    /* a page inside Nema Settings takes the height of its content; our own window is sized below */
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll), socket != 0);
    gtk_container_add(GTK_CONTAINER(scroll), grid);
    gtk_container_add(GTK_CONTAINER(window), scroll);

    if (has_program("powerprofilesctl")) {
        const char *const get[] = { "powerprofilesctl", "get", NULL };
        g_autofree char *current = output(get);
        GtkWidget *profile = combo(profiles, current);

        /* no answer: the power profiles service is not running */
        gtk_widget_set_sensitive(profile, current != NULL && *current != '\0');
        g_signal_connect(profile, "changed", G_CALLBACK(profile_changed), NULL);
        add_row(t("وضع الأداء", "Power profile"), profile);
    }
    {
        g_autofree char *path = idle_path();
        g_autofree char *seconds = nema_get_key(path, "battery_lock_seconds", "0");
        gboolean digits = *seconds != '\0' && seconds[strspn(seconds, "0123456789")] == '\0';

        lock_spin = gtk_spin_button_new_with_range(0, 240, 1);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(lock_spin),
                                  digits ? (double)(g_ascii_strtoull(seconds, NULL, 10) / 60) : 0);
        add_row(t("قفل على البطارية بعد (دقيقة، 0 = مثل الكهرباء)", "Lock on battery after (minutes, 0 = same)"), lock_spin);
        add_row("", button(t("حفظ", "Save"), G_CALLBACK(save_lock), NULL));
    }
    {
        g_autofree char *battery = nema_get_key(conf, "HandleLidSwitch", "suspend");
        g_autofree char *mains = nema_get_key(conf, "HandleLidSwitchExternalPower", "suspend");

        lid_battery = combo(nema_lid_actions, battery);
        lid_mains = combo(nema_lid_actions, mains);
        add_row(t("إغلاق الغطاء على البطارية", "Lid closed, on battery"), lid_battery);
        add_row(t("إغلاق الغطاء على الكهرباء", "Lid closed, plugged in"), lid_mains);
        add_row("", button(t("تطبيق", "Apply"), G_CALLBACK(apply_lid), NULL));
    }
    {
        g_autofree char *zones = output(list_zones);
        g_autofree char *current = output(show_zone);
        g_autofree char *ntp = output(show_ntp);
        g_auto(GStrv) names = g_strsplit_set(zones, " \t\r\n", -1);
        GPtrArray *clean = g_ptr_array_new();

        for (gsize i = 0; names[i] != NULL; i++)
            if (*names[i] != '\0')
                g_ptr_array_add(clean, names[i]);
        g_ptr_array_add(clean, NULL);
        zone = combo((const char *const *)clean->pdata, current);
        g_ptr_array_free(clean, TRUE);
        g_signal_connect(zone, "changed", G_CALLBACK(zone_changed), NULL);
        add_row(t("المنطقة الزمنية", "Time zone"), zone);
        ntp_switch = gtk_switch_new();
        gtk_widget_set_halign(ntp_switch, GTK_ALIGN_START);
        gtk_switch_set_active(GTK_SWITCH(ntp_switch), strcmp(ntp, "yes") == 0);
        g_signal_connect(ntp_switch, "notify::active", G_CALLBACK(ntp_changed), NULL);
        add_row(t("ضبط الوقت تلقائياً", "Set time automatically"), ntp_switch);
    }
    time_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(time_entry), "2026-12-22 14:30:00");
    add_row(t("ضبط يدوي", "Set manually"), time_entry);
    add_row("", button(t("تغيير الوقت", "Change time"), G_CALLBACK(change_time), NULL));
    if (has_program("xterm")) {
        add_row("", button(t("تحديث النظام", "Update the system"), G_CALLBACK(update_system), NULL));
        add_row("", button(t("تغيير كلمة السر", "Change password"), G_CALLBACK(change_password), NULL));
    }
    for (gsize i = 0; i < G_N_ELEMENTS(TOOLS); i++)
        if (has_program(TOOLS[i].program))
            add_row("", button(t(TOOLS[i].ar, TOOLS[i].en), G_CALLBACK(open_tool), &TOOLS[i]));

    if (socket == 0) { /* as tall as the content, but it scrolls instead of going under the task bar */
        GdkDisplay *display = gdk_display_get_default();
        GdkMonitor *monitor = gdk_display_get_primary_monitor(display);
        GdkRectangle area = { 0, 0, 0, 0 };
        int height = 0;

        if (monitor == NULL)
            monitor = gdk_display_get_monitor(display, 0);
        if (monitor != NULL)
            gdk_monitor_get_workarea(monitor, &area);
        gtk_widget_show_all(grid);
        gtk_widget_get_preferred_height(grid, NULL, &height);
        height += 32; /* the border of the window */
        /* 112: the title bar, and the task bar in case the work area does not leave it out */
        if (area.height > 0)
            height = MIN(height, MAX(200, area.height - 112));
        gtk_window_set_default_size(GTK_WINDOW(window), -1, height);
    }
    g_signal_connect(window, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    gtk_widget_show_all(window);
    gtk_main();
    return 0;
}
