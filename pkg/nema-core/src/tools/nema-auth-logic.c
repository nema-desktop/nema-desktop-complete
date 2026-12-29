#include "nema-auth-logic.h"

#include <string.h>

gboolean nema_pick_uid(GVariant *identities, guint32 me, guint32 *uid)
{
    GVariantIter iter;
    const char *kind;
    GVariant *details;
    gboolean found = FALSE;

    g_variant_iter_init(&iter, identities);
    while (g_variant_iter_next(&iter, "(&s@a{sv})", &kind, &details)) {
        guint32 value;

        if (strcmp(kind, "unix-user") == 0 && g_variant_lookup(details, "uid", "u", &value)
            && (!found || value == me)) {
            *uid = value;
            found = TRUE;
        }
        g_variant_unref(details);
    }
    return found;
}
