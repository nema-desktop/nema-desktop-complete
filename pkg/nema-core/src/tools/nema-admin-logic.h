/* nema-admin: which command runs with administrator rights, and what reaches it. */
#ifndef NEMA_ADMIN_LOGIC_H
#define NEMA_ADMIN_LOGIC_H

#include <glib.h>

/* errors: code is the exit status (2 wrong use, 3 the system cannot do it) */
#define NEMA_ADMIN_ERROR (nema_admin_error_quark())
GQuark nema_admin_error_quark(void);

/* A setting: the environment first, then the last assignment in nema.conf. */
char *nema_admin_setting(const char *name, const char *fallback);
int nema_admin_euid(void);
char *nema_admin_text(const char *english, const char *argument); /* translated; argument may be NULL */
gboolean nema_agent_running(const char *proc, int uid);
/* The only variables the privileged program receives, as NAME=value (NULL terminated). */
char **nema_admin_environment(void);
/* The full argv that runs argv with administrator rights. */
char **nema_admin_privileged(const char *const *argv, gboolean gui, int euid, GError **error);
/* The command (argv without "nema-admin") turned into steps (of char **). */
GPtrArray *nema_admin_plan(const char *command, const char *const *args, GError **error);
/* The first of the configured and built-in programs that exists, or NULL. */
char *nema_admin_first(const char *configured, const char *const *candidates);

extern const char *const nema_admin_file_managers[], *const nema_admin_terminals[], *const nema_admin_editors[];

#endif
