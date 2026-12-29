/* Helpers shared by the C tools of Nema Core. */
#ifndef NEMA_COMMON_H
#define NEMA_COMMON_H

#include <glib.h>

/* $NEMA_CONF, else $XDG_CONFIG_HOME/nema, else ~/.config/nema. Caller frees. */
char *nema_conf_dir(void);

/* $XDG_CONFIG_HOME, else ~/.config. Caller frees. */
char *nema_config_home(void);

/* Does $LANG start with "ar"? (the quick test the small windows use) */
gboolean nema_lang_is_arabic(void);

/* Run argv, capture stdout and stderr, give up after timeout_s seconds.
 * c_locale sets LC_ALL=C. Returns the exit status, or 127 when the program
 * could not be run, was killed or timed out. out and err may be NULL;
 * otherwise they always receive a string that the caller frees. */
int nema_run(const char *const *argv, guint timeout_s, gboolean c_locale,
             char **out, char **err);

/* Like nema_run, with text for the program's standard input (may be NULL) and
 * an explicit LC_ALL (NULL keeps the caller's). Output is made valid UTF-8. */
int nema_run_full(const char *const *argv, const char *input, guint timeout_s,
                  const char *lc_all, char **out, char **err);

/* Path of a program installed next to this one, else just its name. */
char *nema_sibling(const char *name);

/* Start argv in its own session and do not wait for it. */
gboolean nema_spawn_detached(const char *const *argv);

#endif
