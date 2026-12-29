/* Prints what the C logic answers, for tests/c/parity.py. */
#include "nema-geometry.h"
#include "nema-network-logic.h"

#include <stdio.h>
#include <string.h>

static void text(const char *s)
{
    putchar('"');
    for (; *s; s++) {
        if (*s == '"' || *s == '\\')
            printf("\\%c", *s);
        else if ((unsigned char)*s < 0x20)
            printf("\\u%04x", (unsigned)*s);
        else
            putchar(*s);
    }
    putchar('"');
}

static void links(GPtrArray *list)
{
    putchar('[');
    for (guint i = 0; i < list->len; i++) {
        const NemaLink *l = g_ptr_array_index(list, i);

        printf("%s[", i ? "," : "");
        text(l->uuid);
        putchar(',');
        text(l->name);
        putchar(']');
    }
    putchar(']');
}

static void network(const char *input)
{
    g_autoptr(GPtrArray) wifi = nema_parse_wifi(input);
    g_autoptr(GPtrArray) wired = NULL;
    g_autoptr(GPtrArray) devices = NULL;

    nema_parse_active(input, &wired, &devices);
    printf("{\"wifi\":[");
    for (guint i = 0; i < wifi->len; i++) {
        const NemaWifi *n = g_ptr_array_index(wifi, i);

        printf("%s[", i ? "," : "");
        text(n->ssid);
        printf(",%s,%ld,%s]", n->used ? "true" : "false", n->signal, n->secure ? "true" : "false");
    }
    printf("],\"wired\":");
    links(wired);
    printf(",\"devices\":");
    links(devices);
    puts("}");
}

static void zone(int argc, char **argv)
{
    g_auto(GStrv) parts = g_strsplit(argv[2], ";", -1);
    NemaRect mons[8];
    guint n = 0;

    for (; parts[n] != NULL && n < G_N_ELEMENTS(mons); n++)
        if (sscanf(parts[n], "%d,%d,%d,%d", &mons[n].x, &mons[n].y, &mons[n].w, &mons[n].h) != 4)
            return;
    for (int i = 3; i < argc; i++) {
        int x, y, here;
        const char *action;

        if (sscanf(argv[i], "%d,%d", &x, &y) != 2)
            return;
        action = nema_zone_for(x, y, mons, n, &here);
        puts(action ? action : "-");
    }
}

int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "network") == 0)
        network(argv[2]);
    else if (argc > 3 && strcmp(argv[1], "zone") == 0)
        zone(argc, argv);
    else
        return 2;
    return 0;
}
