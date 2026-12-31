#include "nema-users-logic.h"

#include <string.h>

/* if the password cannot be set, remove the new account again (no -r: never delete files) */
static const char ADD[] = "useradd -m -s /bin/bash -c \"$2\" -- \"$1\" || exit 1; "
                          "chpasswd || { userdel -- \"$1\"; exit 1; }; "
                          "if [ \"$3\" != - ]; then gpasswd -a \"$1\" \"$3\"; fi";

static gboolean good_name(const char *name)
{
    gsize n = strlen(name);

    if (n == 0 || n > 32 || !(g_ascii_islower(name[0]) || name[0] == '_'))
        return FALSE;
    for (gsize i = 1; i < n; i++)
        if (!(g_ascii_islower(name[i]) || g_ascii_isdigit(name[i]) || name[i] == '_' || name[i] == '-'))
            return FALSE;
    return TRUE;
}

const char *nema_user_check(const char *name, const char *password, const char *full, gboolean arabic)
{
    if (!good_name(name))
        return arabic ? "اسم المستخدم: حروف إنجليزية صغيرة وأرقام و - و _" : "User name: small Latin letters, digits, - and _";
    if (full != NULL && strpbrk(full, ":\n\r") != NULL)
        return arabic ? "الاسم الكامل فيه حرف غير مسموح" : "The full name has a character that is not allowed";
    if (password != NULL && (*password == '\0' || strpbrk(password, "\n\r") != NULL))
        return arabic ? "اكتب كلمة سر" : "Enter a password";
    return NULL;
}

static void user_free(gpointer data)
{
    NemaUser *u = data;

    g_free(u->name);
    g_free(u->full);
    g_free(u);
}

static gboolean person_uid(const char *text)
{
    char *end = NULL;
    guint64 uid;

    if (!g_ascii_isdigit(*text))
        return FALSE;
    uid = g_ascii_strtoull(text, &end, 10);
    return *end == '\0' && uid >= 1000 && uid < 60000;
}

GPtrArray *nema_users_parse(const char *passwd, const char *group, const char *admin_group)
{
    GPtrArray *users = g_ptr_array_new_with_free_func(user_free);
    g_auto(GStrv) groups = g_strsplit(group, "\n", -1);
    g_auto(GStrv) lines = g_strsplit(passwd, "\n", -1);
    g_auto(GStrv) admins = NULL;

    for (gsize i = 0; groups[i] != NULL; i++) {
        g_auto(GStrv) parts = g_strsplit(groups[i], ":", -1);

        if (g_strv_length(parts) == 4 && g_strcmp0(parts[0], admin_group) == 0) {
            g_strfreev(admins);
            admins = g_strsplit(parts[3], ",", -1);
        }
    }
    for (gsize i = 0; lines[i] != NULL; i++) {
        g_auto(GStrv) p = g_strsplit(lines[i], ":", -1);
        NemaUser *u;

        if (g_strv_length(p) != 7 || p[0] == NULL || p[2] == NULL || p[4] == NULL || p[6] == NULL
            || !person_uid(p[2]) || g_str_has_suffix(p[6], "nologin")
            || g_str_has_suffix(p[6], "false"))
            continue;
        u = g_new0(NemaUser, 1);
        u->name = g_strdup(p[0]);
        u->full = g_strndup(p[4], strcspn(p[4], ","));
        u->admin = admins != NULL && *p[0] != '\0' && g_strv_contains((const char *const *)admins, p[0]);
        g_ptr_array_add(users, u);
    }
    return users;
}

gboolean nema_user_may_change(const GPtrArray *users, const char *name, const char *me)
{
    guint admins = 0;
    gboolean is_admin = FALSE;

    for (guint i = 0; i < users->len; i++) {
        const NemaUser *u = g_ptr_array_index(users, i);

        if (u->admin) {
            admins++;
            is_admin |= strcmp(u->name, name) == 0;
        }
    }
    return strcmp(name, me) != 0 && !(admins == 1 && is_admin);
}

char **nema_user_add_argv(const char *name, const char *password, const char *full, gboolean admin,
                          const char *admin_group, gboolean arabic, char **input, const char **error)
{
    const char *const argv[] = { "pkexec", "sh", "-c", ADD, "sh", name, full, admin ? admin_group : "-", NULL };

    *error = nema_user_check(name, password, full, arabic);
    if (*error != NULL)
        return NULL;
    *input = g_strdup_printf("%s:%s\n", name, password);
    return g_strdupv((char **)argv);
}
