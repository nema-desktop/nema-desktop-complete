/* The rules of nema-users. */
#ifndef NEMA_USERS_LOGIC_H
#define NEMA_USERS_LOGIC_H

#include <glib.h>

typedef struct {
    char *name, *full;
    gboolean admin;
} NemaUser;

/* NULL when everything is acceptable, else the problem. password and full may be NULL. */
const char *nema_user_check(const char *name, const char *password, const char *full, gboolean arabic);

/* The accounts of people, from the text of /etc/passwd and /etc/group. */
GPtrArray *nema_users_parse(const char *passwd, const char *group, const char *admin_group);

/* Never remove or demote yourself or the last administrator. */
gboolean nema_user_may_change(const GPtrArray *users, const char *name, const char *me);

/* argv (NULL terminated, free with g_strfreev) that creates an account; the password
 * goes to its standard input, never to the command line. NULL and error if refused. */
char **nema_user_add_argv(const char *name, const char *password, const char *full, gboolean admin,
                          const char *admin_group, gboolean arabic, char **input, const char **error);

#endif
