/* What differs between distributions (C side of data/lib/nema_distro.py). */
#ifndef NEMA_DISTRO_H
#define NEMA_DISTRO_H

#include <glib.h>

typedef enum { NEMA_PACMAN, NEMA_APT, NEMA_DNF } NemaManager;

NemaManager nema_manager(const char *os_release);

/* The command that lists waiting updates, NULL terminated. */
const char *const *nema_updates_argv(NemaManager pm);

/* Interpret that command's result. Returns 0: updates are waiting,
 * 2: none, anything else: the check failed. lines receives a new array
 * (free with g_ptr_array_unref). */
int nema_parse_updates(NemaManager pm, int code, const char *out, GPtrArray **lines);

#endif
