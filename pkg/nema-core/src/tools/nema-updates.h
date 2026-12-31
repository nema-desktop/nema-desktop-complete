#ifndef NEMA_UPDATES_H
#define NEMA_UPDATES_H

#include <glib.h>

/* The text to show, or NULL when there is nothing new since the last notice. */
char *nema_update_notice(const GPtrArray *updates, GHashTable *seen, gboolean ar);

#endif
