/* The rules of nema-control. */
#ifndef NEMA_CONTROL_LOGIC_H
#define NEMA_CONTROL_LOGIC_H

#include <glib.h>

extern const char *const nema_lid_actions[]; /* NULL terminated */

/* argv (free with g_strfreev) that saves the lid behaviour, or NULL for unknown words. */
char **nema_lid_argv(const char *battery, const char *mains);

/* What `timedatectl set-time` accepts, from what a person types; NULL if it is not a time. */
char *nema_parse_time(const char *text);

/* The last key=value of the file, else a copy of fallback. */
char *nema_get_key(const char *path, const char *key, const char *fallback);

/* Set key=value and keep every other line. */
gboolean nema_set_key(const char *path, const char *key, const char *value);

#endif
