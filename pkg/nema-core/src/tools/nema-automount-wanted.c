#include "nema-automount-wanted.h"

gboolean nema_volume_wanted(GVolume *volume)
{
    g_autoptr(GMount) mount = g_volume_get_mount(volume);
    g_autoptr(GDrive) drive = NULL;

    if (mount != NULL || !g_volume_can_mount(volume) || !g_volume_should_automount(volume))
        return FALSE;
    drive = g_volume_get_drive(volume);
    return drive != NULL && (g_drive_is_removable(drive) || g_drive_is_media_removable(drive));
}
