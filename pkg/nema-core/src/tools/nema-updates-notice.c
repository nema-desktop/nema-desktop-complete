#include "nema-updates.h"

char *nema_update_notice(const GPtrArray *updates, GHashTable *seen, gboolean ar)
{
    g_autoptr(GHashTable) unique = g_hash_table_new(g_str_hash, g_str_equal);
    gboolean fresh = FALSE;

    for (guint i = 0; i < updates->len; i++) {
        if (!g_hash_table_contains(seen, g_ptr_array_index(updates, i)))
            fresh = TRUE;
    }
    if (!fresh)
        return NULL;
    return g_strdup_printf(ar ? "تحديثات متاحة: %u" : "Updates available: %u", updates->len);
}
