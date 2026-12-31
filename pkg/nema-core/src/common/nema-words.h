/* Command lines as words, with the rules of a POSIX shell (no expansion, no comments). */
#ifndef NEMA_WORDS_H
#define NEMA_WORDS_H

#include <glib.h>

/* NULL terminated array (g_strfreev), or NULL for an unclosed quote or a trailing backslash. */
char **nema_split_words(const char *line);

/* The words joined so that a shell reads them back unchanged. */
char *nema_join_words(const char *const *words);

/* The words of a desktop file's Exec line, without the %f %U ... placeholders. NULL if unreadable. */
char **nema_exec_words(const char *line);

#endif
