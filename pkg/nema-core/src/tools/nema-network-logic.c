#include "nema-network-logic.h"

#include <stdint.h>
#include <string.h>

GPtrArray *nema_nmcli_fields(const char *line)
{
    GPtrArray *out = g_ptr_array_new_with_free_func(g_free);
    GString *current = g_string_new(NULL);
    gboolean escaped = FALSE;

    for (const char *p = line; *p != '\0'; p++) {
        if (escaped) {
            g_string_append_c(current, *p);
            escaped = FALSE;
        } else if (*p == '\\') {
            escaped = TRUE;
        } else if (*p == ':') {
            g_ptr_array_add(out, g_strdup(current->str));
            g_string_truncate(current, 0);
        } else {
            g_string_append_c(current, *p);
        }
    }
    g_ptr_array_add(out, g_string_free(current, FALSE));
    return out;
}

static char **lines_of(const char *text)
{
    char **lines = g_strsplit(text, "\n", -1);

    for (char **l = lines; *l != NULL; l++) {
        gsize n = strlen(*l);

        if (n > 0 && (*l)[n - 1] == '\r')
            (*l)[n - 1] = '\0';
    }
    return lines;
}

static void wifi_free(gpointer data)
{
    g_free(((NemaWifi *)data)->ssid);
    g_free(data);
}

static int wifi_order(gconstpointer pa, gconstpointer pb)
{
    const NemaWifi *a = *(const NemaWifi *const *)pa, *b = *(const NemaWifi *const *)pb;

    if (a->used != b->used)
        return a->used ? -1 : 1;
    if (a->signal != b->signal)
        return a->signal > b->signal ? -1 : 1;
    return strcmp(a->ssid, b->ssid);
}

static long signal_of(const char *s)
{
    if (*s == '\0' || strspn(s, "0123456789") != strlen(s))
        return 0;
    return (long)MIN(g_ascii_strtoull(s, NULL, 10), 1000000);
}

GPtrArray *nema_parse_wifi(const char *text)
{
    GPtrArray *list = g_ptr_array_new_with_free_func(wifi_free);
    g_auto(GStrv) lines = lines_of(text);

    for (char **line = lines; *line != NULL; line++) {
        g_autoptr(GPtrArray) parts = nema_nmcli_fields(*line);
        const char *ssid;
        NemaWifi *old = NULL;
        gboolean used;
        long signal;

        if (parts->len != 4 || *(const char *)g_ptr_array_index(parts, 3) == '\0')
            continue;
        ssid = g_ptr_array_index(parts, 3);
        used = strcmp(g_ptr_array_index(parts, 0), "*") == 0;
        signal = signal_of(g_ptr_array_index(parts, 1));
        for (guint i = 0; i < list->len && old == NULL; i++) {
            NemaWifi *n = g_ptr_array_index(list, i);

            if (strcmp(n->ssid, ssid) == 0)
                old = n;
        }
        if (old != NULL && (used < old->used || (used == old->used && signal <= old->signal)))
            continue;
        if (old == NULL) {
            old = g_new0(NemaWifi, 1);
            old->ssid = g_strdup(ssid);
            g_ptr_array_add(list, old);
        }
        old->used = used;
        old->signal = signal;
        old->secure = strcmp(g_ptr_array_index(parts, 2), "") != 0 &&
                      strcmp(g_ptr_array_index(parts, 2), "--") != 0;
    }
    g_ptr_array_sort(list, wifi_order);
    return list;
}

static void link_free(gpointer data)
{
    NemaLink *l = data;

    g_free(l->uuid);
    g_free(l->name);
    g_free(l);
}

static void add_link(GPtrArray *list, const char *uuid, const char *name)
{
    NemaLink *l = g_new0(NemaLink, 1);

    l->uuid = g_strdup(uuid);
    l->name = g_strdup(name);
    g_ptr_array_add(list, l);
}

void nema_parse_active(const char *text, GPtrArray **wired, GPtrArray **wifi)
{
    g_auto(GStrv) lines = lines_of(text);

    *wired = g_ptr_array_new_with_free_func(link_free);
    *wifi = g_ptr_array_new_with_free_func(link_free);
    for (char **line = lines; *line != NULL; line++) {
        g_autoptr(GPtrArray) parts = nema_nmcli_fields(*line);
        const char *uuid, *type, *device;

        if (parts->len != 4)
            continue;
        uuid = g_ptr_array_index(parts, 0);
        type = g_ptr_array_index(parts, 1);
        device = g_ptr_array_index(parts, 2);
        if (strcmp(type, "802-3-ethernet") == 0) {
            add_link(*wired, uuid, g_ptr_array_index(parts, 3));
        } else if (strcmp(type, "802-11-wireless") == 0) {
            gboolean known = FALSE;

            for (guint i = 0; i < (*wifi)->len; i++) {
                NemaLink *l = g_ptr_array_index(*wifi, i);

                if (strcmp(l->name, device) == 0) {
                    g_free(l->uuid);
                    l->uuid = g_strdup(uuid);
                    known = TRUE;
                }
            }
            if (!known)
                add_link(*wifi, uuid, device);
        }
    }
}

gboolean nema_needs_password(const char *error)
{
    g_autofree char *low = g_ascii_strdown(error, -1);

    return strstr(low, "secrets") || strstr(low, "password") || strstr(low, "802-11-wireless-security");
}

GPtrArray *nema_connect_argv(const char *ssid, gboolean with_password)
{
    static const char *const head[] = { "nmcli", "--wait", "60" };
    static const char *const tail[] = { "device", "wifi", "connect" };
    GPtrArray *argv = g_ptr_array_new();

    for (gsize i = 0; i < G_N_ELEMENTS(head); i++)
        g_ptr_array_add(argv, (gpointer)(uintptr_t)head[i]);
    if (with_password)
        g_ptr_array_add(argv, (gpointer)(uintptr_t)"--ask");
    for (gsize i = 0; i < G_N_ELEMENTS(tail); i++)
        g_ptr_array_add(argv, (gpointer)(uintptr_t)tail[i]);
    g_ptr_array_add(argv, (gpointer)(uintptr_t)ssid);
    g_ptr_array_add(argv, NULL);
    return argv;
}
