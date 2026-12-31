#ifndef NEMA_AUTH_LOGIC_H
#define NEMA_AUTH_LOGIC_H

#include <glib.h>

/* identities is polkit's a(sa{sv}). The current user if polkit accepts him, else the
 * first user it offers; FALSE if there is none. */
gboolean nema_pick_uid(GVariant *identities, guint32 me, guint32 *uid);

#endif
