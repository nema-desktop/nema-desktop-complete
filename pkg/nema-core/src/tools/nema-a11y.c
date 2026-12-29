/* nema-a11y: large text, high contrast, large pointer and assistive programs.  [--socket ID] */
#include "nema-a11y-logic.h"
#include "nema-common.h"

#include <gtk/gtk.h>
#include <gtk/gtkx.h>
#include <string.h>

static gboolean is_on(const A11ySwitch *item)
{
    const char *command[] = { "nemactl", "get", item->settings[0].key, NULL };
    g_autofree char *out = NULL;

    if (nema_run(command, 10, FALSE, &out, NULL) == 127)
        return FALSE;
    return nema_a11y_same(g_strstrip(out), item->settings[0].on);
}

static void toggled(GObject *widget, GParamSpec *param, gpointer data)
{
    const A11ySwitch *item = data;
    gboolean on = gtk_switch_get_active(GTK_SWITCH(widget));

    (void)param;
    for (gsize i = 0; i < G_N_ELEMENTS(item->settings) && item->settings[i].key != NULL; i++) {
        const char *command[] = { "nemactl", "set", item->settings[i].key,
                                  on ? item->settings[i].on : item->settings[i].off, NULL };

        (void)nema_run(command, 60, FALSE, NULL, NULL);
    }
}

static void start(GtkButton *button, gpointer program)
{
    const char *command[] = { program, NULL };

    (void)button;
    nema_spawn_detached(command);
}

int main(int argc, char **argv)
{
    static const struct { const char *ar, *en, *program; } tools[] = {
        { "قارئ الشاشة", "Screen reader", "orca" },
        { "لوحة مفاتيح على الشاشة", "On-screen keyboard", "onboard" },
    };
    gboolean ar = nema_lang_is_arabic();
    guint64 socket_id = 0;
    GtkWidget *window, *box;

    gtk_init(&argc, &argv);
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--socket") != 0)
            continue;
        if (i + 1 >= argc ||
            !g_ascii_string_to_unsigned(argv[i + 1], 10, 1, G_MAXUINT32, &socket_id, NULL)) {
            g_printerr("nema-a11y: --socket needs a window id\n");
            return 1;
        }
        break;
    }
    if (socket_id != 0) {
        window = gtk_plug_new((Window)socket_id);
    } else {
        window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
        gtk_window_set_title(GTK_WINDOW(window), ar ? "إمكانية الوصول" : "Accessibility");
    }
    box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_container_set_border_width(GTK_CONTAINER(box), 16);
    gtk_container_add(GTK_CONTAINER(window), box);

    for (gsize i = 0; i < A11Y_SWITCHES; i++) {
        const A11ySwitch *item = &nema_a11y_switches[i];
        GtkWidget *line = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        GtkWidget *label = gtk_label_new(ar ? item->ar : item->en);
        GtkWidget *toggle = gtk_switch_new();

        gtk_label_set_xalign(GTK_LABEL(label), 0);
        gtk_box_pack_start(GTK_BOX(line), label, TRUE, TRUE, 0);
        gtk_switch_set_active(GTK_SWITCH(toggle), is_on(item));
        g_signal_connect(toggle, "notify::active", G_CALLBACK(toggled),
                         (gpointer)(uintptr_t)item);
        gtk_box_pack_end(GTK_BOX(line), toggle, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(box), line, FALSE, FALSE, 0);
    }
    for (gsize i = 0; i < G_N_ELEMENTS(tools); i++) {
        g_autofree char *found = g_find_program_in_path(tools[i].program);
        GtkWidget *button = gtk_button_new_with_label(ar ? tools[i].ar : tools[i].en);

        gtk_widget_set_sensitive(button, found != NULL);
        g_signal_connect(button, "clicked", G_CALLBACK(start),
                         (gpointer)(uintptr_t)tools[i].program);
        gtk_box_pack_start(GTK_BOX(box), button, FALSE, FALSE, 0);
    }
    g_signal_connect(window, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    gtk_widget_show_all(window);
    gtk_main();
    return 0;
}
