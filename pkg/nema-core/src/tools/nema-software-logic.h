/* The rules of the software centre: which commands run, and reading their output. */
#ifndef NEMA_SOFTWARE_LOGIC_H
#define NEMA_SOFTWARE_LOGIC_H

#include "nema-distro.h"

typedef struct {
    char *name, *version, *description;
    gboolean installed;
} NemaPackage;

typedef enum { NEMA_FIND_SEARCH, NEMA_FIND_INSTALLED, NEMA_FIND_FEATURED } NemaFind;

/* Runs argv in the C locale and returns what it printed (never NULL). Replaced in the tests. */
typedef char *(*NemaQueryFn)(const char *const *argv, void *data);

GPtrArray *nema_parse_search(const char *text); /* `pacman -Ss` output */
/* "name<TAB>version<TAB>description" lines; installed (may be NULL) is a set of names. */
GPtrArray *nema_parse_table(const char *text, GHashTable *installed);
/* argv (g_strfreev) of "install" or "remove" as root; NULL for a bad action or name. */
char **nema_package_argv(const char *action, const char *name, NemaManager pm);
/* The same operation, only listing the packages it would touch. */
char **nema_preview_argv(const char *action, const char *name, NemaManager pm);
GPtrArray *nema_planned(const char *text, NemaManager pm);  /* package names (char *) */
/* The essential packages among them that must not be removed, sorted and joined; "" if none. */
char *nema_blocked(const char *action, const GPtrArray *packages);
/* value: the search text (char *) for SEARCH, a NULL terminated list for FEATURED. */
GPtrArray *nema_find(NemaFind kind, const char *text, const char *const *names, NemaManager pm, NemaQueryFn run,
                     void *data);

#endif
