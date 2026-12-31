#include "nema-i18n.h"
#include "nema-common.h"

#include <string.h>

static char *conf_language(void)
{
    g_autofree char *dir = nema_conf_dir();
    g_autofree char *path = g_build_filename(dir, "nema.conf", NULL);
    g_autofree char *content = NULL;
    g_auto(GStrv) lines = NULL;

    if (!g_file_get_contents(path, &content, NULL, NULL))
        return NULL;
    lines = g_strsplit(content, "\n", -1);
    for (char **line = lines; *line != NULL; line++) {
        const char *p = *line;
        const char *start;

        while (g_ascii_isspace(*p))
            p++;
        if (!g_str_has_prefix(p, "NEMA_LANG"))
            continue;
        p += strlen("NEMA_LANG");
        while (g_ascii_isspace(*p))
            p++;
        if (*p++ != '=')
            continue;
        while (g_ascii_isspace(*p))
            p++;
        if (*p == '"' || *p == '\'')
            p++;
        start = p;
        while (g_ascii_isalpha(*p) || (*p != '\0' && strchr("_@.-", *p) != NULL))
            p++;
        if (p > start)
            return g_strndup(start, (gsize)(p - start));
    }
    return NULL;
}

/* "ar_EG.UTF-8" -> "ar"; NULL for empty, "C" and "POSIX". */
static char *language_code(const char *raw)
{
    char *code;

    if (raw == NULL || *raw == '\0')
        return NULL;
    code = g_ascii_strdown(raw, (gssize)strcspn(raw, "_.@-"));
    if (*code == '\0' || strcmp(code, "c") == 0 || strcmp(code, "posix") == 0) {
        g_free(code);
        return NULL;
    }
    return code;
}

char *nema_language(void)
{
    g_autofree char *from_conf = conf_language();
    g_autofree char *first_of_language = NULL;
    const char *language = g_getenv("LANGUAGE");
    const char *candidates[6];

    if (language != NULL)
        first_of_language = g_strndup(language, strcspn(language, ":"));
    candidates[0] = g_getenv("NEMA_LANG");
    candidates[1] = from_conf;
    candidates[2] = g_getenv("LC_ALL");
    candidates[3] = g_getenv("LC_MESSAGES");
    candidates[4] = first_of_language;
    candidates[5] = g_getenv("LANG");
    for (gsize i = 0; i < G_N_ELEMENTS(candidates); i++) {
        char *code = language_code(candidates[i]);

        if (code != NULL)
            return code;
    }
    return g_strdup("en");
}

/* Turn the two characters "\n" into a newline. */
static char *unescape_newlines(const char *s, gsize len)
{
    GString *out = g_string_sized_new(len);

    for (gsize i = 0; i < len; i++) {
        if (s[i] == '\\' && i + 1 < len && s[i + 1] == 'n') {
            g_string_append_c(out, '\n');
            i++;
        } else {
            g_string_append_c(out, s[i]);
        }
    }
    return g_string_free(out, FALSE);
}

static char *lookup(const char *path, const char *text)
{
    g_autofree char *content = NULL;
    g_auto(GStrv) lines = NULL;
    char *found = NULL;

    if (!g_file_get_contents(path, &content, NULL, NULL))
        return NULL;
    lines = g_strsplit(content, "\n", -1);
    for (char **line = lines; *line != NULL; line++) {
        gsize len = strlen(*line);
        const char *tab;
        g_autofree char *key = NULL;

        if (len > 0 && (*line)[len - 1] == '\r')
            (*line)[--len] = '\0';
        tab = strchr(*line, '\t');
        if (len == 0 || **line == '#' || tab == NULL)
            continue;
        key = unescape_newlines(*line, (gsize)(tab - *line));
        if (strcmp(key, text) == 0) {
            g_free(found); /* the last entry wins */
            found = unescape_newlines(tab + 1, strlen(tab + 1));
        }
    }
    return found;
}

char *nema_translate(const char *text, const char *lang, const char *extra_share)
{
    const char *dirs[] = { g_getenv("NEMA_SHARE"), "/usr/share/nema-desktop", extra_share };
    g_autofree char *name = g_strconcat(lang, ".tsv", NULL);

    for (gsize i = 0; i < G_N_ELEMENTS(dirs); i++) {
        g_autofree char *path = NULL;
        char *found;

        if (dirs[i] == NULL || *dirs[i] == '\0')
            continue;
        path = g_build_filename(dirs[i], "i18n", name, NULL);
        if (!g_file_test(path, G_FILE_TEST_IS_REGULAR))
            continue;
        found = lookup(path, text); /* only the first table is read */
        return found != NULL ? found : g_strdup(text);
    }
    return g_strdup(text);
}

char *nema_format(const char *format, const char *const *args, guint n_args)
{
    GString *out = g_string_new(NULL);
    guint used = 0;

    for (const char *p = format; *p != '\0'; p++) {
        if (*p != '%') {
            g_string_append_c(out, *p);
            continue;
        }
        p++;
        if (*p == '%') {
            g_string_append_c(out, '%');
        } else if (*p == 's' && used < n_args) {
            g_string_append(out, args[used++]);
        } else {
            goto mismatch;
        }
    }
    if (used == n_args)
        return g_string_free(out, FALSE);
mismatch:
    g_string_free(out, TRUE);
    return NULL;
}
