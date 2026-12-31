#include "nema-control-logic.h"

#include <errno.h>
#include <string.h>

const char *const nema_lid_actions[] = { "suspend", "lock", "ignore", "poweroff", NULL };

static const char LID_SCRIPT[] =
    "mkdir -p /etc/systemd/logind.conf.d && printf \"[Login]\\nHandleLidSwitch=%s\\n"
    "HandleLidSwitchExternalPower=%s\\n\" \"$1\" \"$2\" > /etc/systemd/logind.conf.d/50-nema.conf "
    "&& systemctl kill -s HUP systemd-logind";

char **nema_lid_argv(const char *battery, const char *mains)
{
    const char *const argv[] = { "pkexec", "sh", "-c", LID_SCRIPT, "sh", battery, mains, NULL };

    if (battery == NULL || mains == NULL || !g_strv_contains(nema_lid_actions, battery)
        || !g_strv_contains(nema_lid_actions, mains))
        return NULL;
    return g_strdupv((char **)argv);
}

static gboolean number(const char **p, int min_digits, int max_digits, int low, int high, int *out)
{
    int n = 0, value = 0;

    while (n < max_digits && g_ascii_isdigit((*p)[n]))
        value = value * 10 + ((*p)[n++] - '0');
    if (n < min_digits || value < low || value > high)
        return FALSE;
    *p += n;
    *out = value;
    return TRUE;
}

static gboolean literal(const char **p, char c)
{
    if (**p != c)
        return FALSE;
    (*p)++;
    return TRUE;
}

/* H:M or H:M:S, to the end of the text */
static gboolean clock_time(const char *p, int *h, int *m, int *s)
{
    *s = 0;
    if (!number(&p, 1, 2, 0, 23, h) || !literal(&p, ':') || !number(&p, 1, 2, 0, 59, m))
        return FALSE;
    if (*p == ':' && (!literal(&p, ':') || !number(&p, 1, 2, 0, 59, s)))
        return FALSE;
    return *p == '\0';
}

/* one space between words, Arabic and Persian digits as Latin ones */
static char *tidy(const char *text)
{
    g_autofree char *valid = g_utf8_make_valid(text, -1);
    GString *out = g_string_new(NULL);
    gboolean space = FALSE;

    for (const char *p = valid; *p != '\0'; p = g_utf8_next_char(p)) {
        gunichar c = g_utf8_get_char(p);

        if (g_unichar_isspace(c)) {
            space = out->len > 0;
            continue;
        }
        if (space)
            g_string_append_c(out, ' ');
        space = FALSE;
        if (c >= 0x0660 && c <= 0x0669)
            c = '0' + (c - 0x0660);
        else if (c >= 0x06F0 && c <= 0x06F9)
            c = '0' + (c - 0x06F0);
        g_string_append_unichar(out, c);
    }
    return g_string_free(out, FALSE);
}

char *nema_parse_time(const char *text)
{
    g_autofree char *clean = tidy(text);
    const char *p = clean;
    int year, month, day, h, m, s;

    if (number(&p, 4, 4, 1, 9999, &year) && literal(&p, '-') && number(&p, 1, 2, 1, 12, &month) && literal(&p, '-')
        && number(&p, 1, 2, 1, 31, &day)) {
        if (!g_date_valid_dmy((GDateDay)day, (GDateMonth)month, (GDateYear)year))
            return NULL;
        if (*p == '\0')
            return g_strdup_printf("%04d-%02d-%02d", year, month, day);
        if (literal(&p, ' ') && clock_time(p, &h, &m, &s))
            return g_strdup_printf("%04d-%02d-%02d %02d:%02d:%02d", year, month, day, h, m, s);
        return NULL;
    }
    if (clock_time(clean, &h, &m, &s))
        return g_strdup_printf("%02d:%02d:%02d", h, m, s);
    return NULL;
}

static char **lines_of(const char *path, int *problem)
{
    g_autofree char *text = NULL;
    g_autoptr(GError) error = NULL;
    char **lines;
    guint n;

    *problem = 0;
    if (!g_file_get_contents(path, &text, NULL, &error)) {
        if (!g_error_matches(error, G_FILE_ERROR, G_FILE_ERROR_NOENT))
            *problem = 1;
        return g_new0(char *, 1);
    }
    lines = g_strsplit(text, "\n", -1);
    n = g_strv_length(lines);
    for (guint i = 0; i < n; i++)
        if (g_str_has_suffix(lines[i], "\r"))
            lines[i][strlen(lines[i]) - 1] = '\0';
    if (n > 0 && *lines[n - 1] == '\0')
        g_clear_pointer(&lines[n - 1], g_free);
    return lines;
}

static gboolean has_key(const char *line, const char *key)
{
    g_autofree char *name = g_strndup(line, strcspn(line, "="));

    return strcmp(g_strstrip(name), key) == 0;
}

char *nema_get_key(const char *path, const char *key, const char *fallback)
{
    int problem;
    g_auto(GStrv) lines = lines_of(path, &problem);
    char *found = g_strdup(fallback);

    for (gsize i = 0; lines[i] != NULL; i++) {
        const char *eq = strchr(lines[i], '=');

        if (eq != NULL && has_key(lines[i], key)) {
            g_free(found);
            found = g_strstrip(g_strdup(eq + 1));
        }
    }
    return found;
}

gboolean nema_set_key(const char *path, const char *key, const char *value)
{
    int problem;
    g_auto(GStrv) lines = lines_of(path, &problem);
    g_autoptr(GString) out = g_string_new(NULL);
    g_autofree char *dir = g_path_get_dirname(path);

    if (problem) /* a file that cannot be read is not overwritten */
        return FALSE;
    for (gsize i = 0; lines[i] != NULL; i++)
        if (!has_key(lines[i], key))
            g_string_append_printf(out, "%s\n", lines[i]);
    g_string_append_printf(out, "%s=%s\n", key, value);
    if (g_mkdir_with_parents(dir, 0755) != 0)
        return FALSE;
    return g_file_set_contents(path, out->str, -1, NULL);
}
