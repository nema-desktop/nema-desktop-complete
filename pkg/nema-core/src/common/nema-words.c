#include "nema-words.h"

#include <string.h>

char **nema_split_words(const char *line)
{
    GPtrArray *words = g_ptr_array_new_with_free_func(g_free);
    GString *word = NULL;
    char quote = 0;

    for (const char *p = line; *p != '\0'; p++) {
        char c = *p;

        if (quote == '\'') {
            if (c == '\'')
                quote = 0;
            else
                g_string_append_c(word, c);
        } else if (c == '\\' && (quote == 0 || p[1] == '"' || p[1] == '\\' || p[1] == '\0')) {
            if (p[1] == '\0')
                goto broken;
            if (word == NULL)
                word = g_string_new(NULL);
            g_string_append_c(word, *++p);
        } else if (quote == '"') {
            if (c == '"')
                quote = 0;
            else
                g_string_append_c(word, c);
        } else if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            if (word != NULL) {
                g_ptr_array_add(words, g_string_free(word, FALSE));
                word = NULL;
            }
        } else {
            if (word == NULL)
                word = g_string_new(NULL);
            if (c == '"' || c == '\'')
                quote = c;
            else
                g_string_append_c(word, c);
        }
    }
    if (quote != 0)
        goto broken;
    if (word != NULL)
        g_ptr_array_add(words, g_string_free(word, FALSE));
    g_ptr_array_add(words, NULL);
    return (char **)g_ptr_array_free(words, FALSE);

broken:
    if (word != NULL)
        g_string_free(word, TRUE);
    g_ptr_array_unref(words);
    return NULL;
}

char *nema_join_words(const char *const *words)
{
    static const char plain[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_@%+=:,./-";
    GString *out = g_string_new(NULL);

    for (gsize i = 0; words[i] != NULL; i++) {
        const char *w = words[i];

        if (i > 0)
            g_string_append_c(out, ' ');
        if (*w != '\0' && w[strspn(w, plain)] == '\0') {
            g_string_append(out, w);
            continue;
        }
        g_string_append_c(out, '\'');
        for (; *w != '\0'; w++) {
            if (*w == '\'')
                g_string_append(out, "'\"'\"'");
            else
                g_string_append_c(out, *w);
        }
        g_string_append_c(out, '\'');
    }
    return g_string_free(out, FALSE);
}

static gboolean field_code(const char *p)
{
    return p[0] == '%' && p[1] != '\0' && strchr("fFuUdDnNickvm", p[1]) != NULL;
}

char **nema_exec_words(const char *line)
{
    g_autoptr(GString) marked = g_string_new(NULL);
    g_auto(GStrv) parts = NULL;
    GPtrArray *out;

    /* %% is a percent sign: keep it out of the way while the codes are read */
    for (const char *p = line; *p != '\0'; p++) {
        if (p[0] == '%' && p[1] == '%') {
            g_string_append_c(marked, '\x01');
            p++;
        } else {
            g_string_append_c(marked, *p);
        }
    }
    parts = nema_split_words(marked->str);
    if (parts == NULL)
        return NULL;
    out = g_ptr_array_new();
    for (gsize i = 0; parts[i] != NULL; i++) {
        GString *clean = g_string_new(NULL);
        gboolean only_code = field_code(parts[i]) && parts[i][2] == '\0';

        for (const char *p = parts[i]; *p != '\0'; p++) {
            if (field_code(p))
                p++;
            else
                g_string_append_c(clean, *p == '\x01' ? '%' : *p);
        }
        if (clean->len > 0 || !only_code)
            g_ptr_array_add(out, g_string_free(clean, FALSE));
        else
            g_string_free(clean, TRUE);
    }
    g_ptr_array_add(out, NULL);
    return (char **)g_ptr_array_free(out, FALSE);
}
