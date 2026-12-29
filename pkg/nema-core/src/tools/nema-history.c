#include "nema-history.h"

#include <string.h>

void nema_history_init(NemaHistory *h, guint limit, glong max_chars)
{
    g_queue_init(&h->items);
    h->limit = limit;
    h->max_chars = max_chars;
}

static gboolean blank(const char *text)
{
    for (const char *p = text; *p != '\0'; p = g_utf8_next_char(p))
        if (!g_unichar_isspace(g_utf8_get_char(p)))
            return FALSE;
    return TRUE;
}

void nema_history_add(NemaHistory *h, const char *text)
{
    GList *old;
    char *copy;

    if (text == NULL || !g_utf8_validate(text, -1, NULL) || blank(text) ||
        g_utf8_strlen(text, -1) > h->max_chars)
        return;
    copy = g_strdup(text); /* text may point into the list */
    old = g_queue_find_custom(&h->items, copy, (GCompareFunc)strcmp);
    if (old != NULL) {
        g_free(old->data);
        g_queue_delete_link(&h->items, old);
    }
    g_queue_push_head(&h->items, copy);
    while (g_queue_get_length(&h->items) > h->limit)
        g_free(g_queue_pop_tail(&h->items));
}

void nema_history_clear(NemaHistory *h)
{
    g_queue_clear_full(&h->items, g_free);
}

char *nema_history_label(const char *text, glong max)
{
    GString *out = g_string_new(NULL);
    gboolean space = FALSE;
    glong count = 0;

    for (const char *p = text; *p != '\0' && count < max; p = g_utf8_next_char(p)) {
        gunichar c = g_utf8_get_char(p);

        if (g_unichar_isspace(c)) {
            space = out->len > 0;
            continue;
        }
        if (space) {
            g_string_append_c(out, ' ');
            space = FALSE;
            if (++count >= max)
                break;
        }
        g_string_append_unichar(out, c);
        count++;
    }
    return g_string_free(out, FALSE);
}
