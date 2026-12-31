/* nema-automount: mount removable drives when they are plugged in (through GVfs). */
#include "nema-automount-wanted.h"
#include "nema-common.h"

#include <gtk/gtk.h>

static gboolean have_gtk;

static void notify(const char *title, const char *body)
{
    g_autofree char *program = g_find_program_in_path("notify-send");
    const char *command[] = { "notify-send", "-i", "drive-removable-media", title, body, NULL };

    if (program != NULL)
        nema_spawn_detached(command);
}

static void mounted(GObject *source, GAsyncResult *result, gpointer data)
{
    GVolume *volume = G_VOLUME(source);
    g_autofree char *name = g_volume_get_name(volume);
    g_autoptr(GError) error = NULL;

    (void)data;
    if (!g_volume_mount_finish(volume, result, &error)) {
        notify(name, error->message);
        return;
    }
    notify(name, nema_lang_is_arabic() ? "تم توصيل القرص" : "Drive mounted");
}

static void on_added(GVolumeMonitor *monitor, GVolume *volume, gpointer data)
{
    g_autoptr(GMountOperation) operation = NULL;

    (void)monitor;
    (void)data;
    if (!nema_volume_wanted(volume))
        return;
    if (have_gtk) /* asks for the password of an encrypted drive */
        operation = gtk_mount_operation_new(NULL);
    g_volume_mount(volume, G_MOUNT_MOUNT_NONE, operation, NULL, mounted, NULL);
}

int main(int argc, char **argv)
{
    g_autoptr(GVolumeMonitor) monitor = NULL;
    g_autoptr(GMainLoop) loop = NULL;
    GList *volumes;

    have_gtk = gtk_init_check(&argc, &argv);
    monitor = g_volume_monitor_get();
    g_signal_connect(monitor, "volume-added", G_CALLBACK(on_added), NULL);
    volumes = g_volume_monitor_get_volumes(monitor);
    for (GList *l = volumes; l != NULL; l = l->next)
        on_added(monitor, l->data, NULL);
    g_list_free_full(volumes, g_object_unref);
    loop = g_main_loop_new(NULL, FALSE);
    g_main_loop_run(loop);
    return 0;
}
