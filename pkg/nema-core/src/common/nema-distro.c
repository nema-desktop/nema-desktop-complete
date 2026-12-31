#include "nema-distro.h"

#include <string.h>

static gboolean family(const char *id, NemaManager *pm)
{
    static const struct { const char *id; NemaManager pm; } families[] = {
        { "arch", NEMA_PACMAN }, { "debian", NEMA_APT }, { "ubuntu", NEMA_APT },
        { "fedora", NEMA_DNF }, { "rhel", NEMA_DNF },
    };

    for (gsize i = 0; i < G_N_ELEMENTS(families); i++) {
        if (strcmp(id, families[i].id) == 0) {
            *pm = families[i].pm;
            return TRUE;
        }
    }
    return FALSE;
}

/* Words of s, separated by any amount of white space. */
static GPtrArray *words(const char *s)
{
    GPtrArray *list = g_ptr_array_new_with_free_func(g_free);

    while (*s != '\0') {
        const char *start;

        while (g_ascii_isspace(*s))
            s++;
        start = s;
        while (*s != '\0' && !g_ascii_isspace(*s))
            s++;
        if (s > start)
            g_ptr_array_add(list, g_strndup(start, (gsize)(s - start)));
    }
    return list;
}

NemaManager nema_manager(const char *os_release)
{
    g_autofree char *content = NULL;
    g_autofree char *id = NULL;
    g_autofree char *like = NULL;
    g_autofree char *apt = NULL;
    g_autofree char *dnf = NULL;
    NemaManager pm;

    if (g_file_get_contents(os_release, &content, NULL, NULL)) {
        g_auto(GStrv) lines = g_strsplit(content, "\n", -1);

        for (char **line = lines; *line != NULL; line++) {
            char *value;
            char **slot;
            gsize len;

            g_strstrip(*line);
            value = strchr(*line, '=');
            if (value == NULL)
                continue;
            *value++ = '\0';
            if (strcmp(*line, "ID") == 0)
                slot = &id;
            else if (strcmp(*line, "ID_LIKE") == 0)
                slot = &like;
            else
                continue;
            while (*value == '"' || *value == '\'')
                value++;
            len = strlen(value);
            while (len > 0 && (value[len - 1] == '"' || value[len - 1] == '\''))
                value[--len] = '\0';
            g_free(*slot);
            *slot = g_strdup(value);
        }
    }
    {
        const char *values[] = { id, like };

        for (gsize v = 0; v < G_N_ELEMENTS(values); v++) {
            g_autoptr(GPtrArray) names = words(values[v] != NULL ? values[v] : "");

            for (guint i = 0; i < names->len; i++)
                if (family(g_ptr_array_index(names, i), &pm))
                    return pm;
        }
    }
    /* apt-get and dnf first: Debian has a game called pacman */
    apt = g_find_program_in_path("apt-get");
    if (apt != NULL)
        return NEMA_APT;
    dnf = g_find_program_in_path("dnf");
    return dnf != NULL ? NEMA_DNF : NEMA_PACMAN;
}

const char *const *nema_updates_argv(NemaManager pm)
{
    static const char *const pacman[] = { "checkupdates", NULL };
    static const char *const apt[] = { "apt-get", "-s", "--with-new-pkgs", "upgrade", NULL };
    static const char *const dnf[] = { "dnf", "-q", "check-update", NULL };

    return pm == NEMA_PACMAN ? pacman : pm == NEMA_APT ? apt : dnf;
}

int nema_parse_updates(NemaManager pm, int code, const char *out, GPtrArray **lines)
{
    GPtrArray *list = g_ptr_array_new_with_free_func(g_free);
    g_auto(GStrv) rows = NULL;

    *lines = list;
    if (pm == NEMA_APT && code != 0)
        return code;
    if (pm == NEMA_DNF && code != 0 && code != 100)
        return code;
    rows = g_strsplit(out, "\n", -1);
    for (char **row = rows; *row != NULL; row++) {
        gsize len = strlen(*row);

        if (len > 0 && (*row)[len - 1] == '\r')
            (*row)[--len] = '\0';
        if (pm == NEMA_PACMAN) {
            if (len > 0 || row[1] != NULL) /* no line after the last newline */
                g_ptr_array_add(list, g_strdup(*row));
        } else if (pm == NEMA_APT) {
            if (g_str_has_prefix(*row, "Inst ")) {
                g_autoptr(GPtrArray) w = words(*row);

                if (w->len > 1)
                    g_ptr_array_add(list, g_strdup(g_ptr_array_index(w, 1)));
            }
        } else {
            g_autoptr(GPtrArray) w = words(*row);

            if (g_str_has_prefix(*row, "Obsoleting"))
                break;
            if (w->len == 3)
                g_ptr_array_add(list, g_strdup(g_ptr_array_index(w, 0)));
        }
    }
    if (pm == NEMA_PACMAN)
        return code;
    return list->len > 0 ? 0 : 2;
}
