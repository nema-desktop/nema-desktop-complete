/* nema-clipboard: text clipboard history (kept in memory only).  daemon | show */
#include "nema-history.h"

#include <errno.h>
#include <glib-unix.h>
#include <gtk/gtk.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>

/* password managers mark secrets with this target */
#define SECRET "x-kde-passwordManagerHint"

static NemaHistory history;
static GtkClipboard *clip;
static GtkWidget *menu;

static char *pid_file(void)
{
    const char *runtime = g_getenv("XDG_RUNTIME_DIR");

    if (runtime != NULL && *runtime != '\0')
        return g_build_filename(runtime, "nema-clipboard.pid", NULL);
    return g_build_filename(g_get_home_dir(), ".cache", "nema-clipboard.pid", NULL);
}

static int show(void)
{
    g_autofree char *path = pid_file();
    g_autofree char *content = NULL;
    g_autofree char *proc = NULL;
    g_autofree char *cmdline = NULL;
    g_autoptr(GError) error = NULL;
    const char *why = "stale pid file";
    gint64 pid = 0;
    gsize length = 0;

    if (!g_file_get_contents(path, &content, NULL, &error)) {
        why = error->message;
        goto fail;
    }
    if (!g_ascii_string_to_signed(g_strstrip(content), 10, 1, G_MAXINT32, &pid, NULL))
        goto fail;
    proc = g_strdup_printf("/proc/%d/cmdline", (int)pid);
    if (!g_file_get_contents(proc, &cmdline, &length, &error)) {
        why = error->message;
        goto fail;
    }
    for (gsize i = 0; i < length; i++) /* arguments are NUL separated */
        if (cmdline[i] == '\0')
            cmdline[i] = ' ';
    if (strstr(cmdline, "nema-clipboard") == NULL)
        goto fail;
    if (kill((pid_t)pid, SIGUSR1) != 0) {
        why = g_strerror(errno);
        goto fail;
    }
    return 0;
fail:
    g_printerr("nema-clipboard: the daemon is not running (%s)\n", why);
    return 1;
}

static void changed(void)
{
    GdkAtom *targets = NULL;
    int count = 0;
    g_autofree char *text = NULL;

    if (gtk_clipboard_wait_for_targets(clip, &targets, &count)) {
        gboolean secret = FALSE;

        for (int i = 0; i < count; i++) {
            g_autofree char *name = gdk_atom_name(targets[i]);

            if (strcmp(name, SECRET) == 0)
                secret = TRUE;
        }
        g_free(targets);
        if (secret)
            return;
    }
    text = gtk_clipboard_wait_for_text(clip);
    nema_history_add(&history, text);
}

static void chosen(GtkMenuItem *item, gpointer data)
{
    (void)data;
    gtk_clipboard_set_text(clip, g_object_get_data(G_OBJECT(item), "text"), -1);
}

static void clear(GtkMenuItem *item, gpointer data)
{
    (void)item;
    (void)data;
    nema_history_clear(&history);
}

static gboolean popup(gpointer data)
{
    const char *lang = g_getenv("LANG");
    GtkWidget *item;

    (void)data;
    if (history.items.head == NULL)
        return G_SOURCE_CONTINUE;
    if (menu != NULL) {
        gtk_widget_destroy(menu);
        g_clear_object(&menu);
    }
    menu = gtk_menu_new();
    g_object_ref_sink(menu);
    for (GList *l = history.items.head; l != NULL; l = l->next) {
        g_autofree char *label = nema_history_label(l->data, 60);

        item = gtk_menu_item_new_with_label(label);
        g_object_set_data_full(G_OBJECT(item), "text", g_strdup(l->data), g_free);
        g_signal_connect(item, "activate", G_CALLBACK(chosen), NULL);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
    }
    item = gtk_menu_item_new_with_label(lang != NULL && g_str_has_prefix(lang, "ar")
                                        ? "مسح السجل" : "Clear history");
    g_signal_connect(item, "activate", G_CALLBACK(clear), NULL);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
    gtk_widget_show_all(menu);
    gtk_menu_popup_at_pointer(GTK_MENU(menu), NULL);
    return G_SOURCE_CONTINUE;
}

static int run_daemon(int argc, char **argv)
{
    g_autofree char *path = pid_file();
    g_autofree char *pid = g_strdup_printf("%ld", (long)getpid());
    g_autoptr(GError) error = NULL;

    gtk_init(&argc, &argv);
    nema_history_init(&history, 30, 100000);
    clip = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    g_signal_connect(clip, "owner-change", G_CALLBACK(changed), NULL);
    g_unix_signal_add(SIGUSR1, popup, NULL);
    if (!g_file_set_contents(path, pid, -1, &error)) {
        g_printerr("nema-clipboard: %s\n", error->message);
        return 1;
    }
    gtk_main();
    nema_history_clear(&history);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "daemon") == 0)
        return run_daemon(argc, argv);
    return show();
}
