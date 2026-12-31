/* Clipboard history: newest first, unique, bounded, kept in memory only. */
#ifndef NEMA_HISTORY_H
#define NEMA_HISTORY_H

#include <glib.h>

typedef struct {
    GQueue items; /* char * */
    guint limit;
    glong max_chars;
} NemaHistory;

void nema_history_init(NemaHistory *h, guint limit, glong max_chars);
void nema_history_add(NemaHistory *h, const char *text);
void nema_history_clear(NemaHistory *h);

/* One-line menu label: white space collapsed, at most max characters. */
char *nema_history_label(const char *text, glong max);

#endif
