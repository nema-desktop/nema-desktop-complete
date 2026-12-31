#ifndef NEMA_AUTOMOUNT_WANTED_H
#define NEMA_AUTOMOUNT_WANTED_H

#include <gio/gio.h>

/* Only removable media that the system says may be mounted by itself. */
gboolean nema_volume_wanted(GVolume *volume);

#endif
