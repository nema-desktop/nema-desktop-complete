/* Translations: same rules and same TSV files as data/lib/nema_i18n.py. */
#ifndef NEMA_I18N_H
#define NEMA_I18N_H

#include <glib.h>

/* Two or three letter code, "en" when nothing is set. Caller frees. */
char *nema_language(void);

/* Translation of text for lang, or text itself. extra_share is one more
 * directory to search after the standard ones (may be NULL). Caller frees. */
char *nema_translate(const char *text, const char *lang, const char *extra_share);

/* Replace each %s by the next argument and %% by %. Returns NULL when the
 * number of arguments does not match or another conversion is used.
 * The text is never passed to printf. Caller frees. */
char *nema_format(const char *format, const char *const *args, guint n_args);

#endif
