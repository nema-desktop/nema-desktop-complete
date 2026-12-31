#include "nema-appmenu-logic.h"

#include <glib/gstdio.h>
#include <string.h>

typedef struct {
    const char *category, *title, *icon;
} Group;

/* first match wins */
static const Group GROUPS[] = {
    { "AudioVideo", "Multimedia", "applications-multimedia" },
    { "Audio", "Multimedia", "applications-multimedia" },
    { "Video", "Multimedia", "applications-multimedia" },
    { "Development", "Development", "applications-development" },
    { "Education", "Education", "applications-science" },
    { "Game", "Games", "applications-games" },
    { "Graphics", "Graphics", "applications-graphics" },
    { "Network", "Internet", "applications-internet" },
    { "Office", "Office", "applications-office" },
    { "Science", "Science", "applications-science" },
    { "Settings", "Settings", "preferences-system" },
    { "System", "System", "applications-system" },
    { "Utility", "Accessories", "applications-accessories" },
};
static const Group OTHER = { NULL, "Other", "applications-other" };

typedef struct {
    char *name, *icon, *command, *sort;
} App;

typedef struct {
    const Group *group;
    GList *apps; /* of App, in the order found */
} Menu;

typedef struct {
    char *lang;
    char **desktops;
    GHashTable *seen;
    GList *menus; /* of Menu */
} Build;

static void app_free(gpointer data)
{
    App *a = data;

    g_free(a->name);
    g_free(a->icon);
    g_free(a->command);
    g_free(a->sort);
    g_free(a);
}

/* The [Desktop Entry] keys of one file (the localized Name wins), or NULL. */
static GHashTable *read_entry(const char *path, const char *lang)
{
    g_autofree char *raw = NULL;
    g_autofree char *text = NULL;
    g_auto(GStrv) lines = NULL;
    gsize size = 0;
    gboolean inside = FALSE;
    GHashTable *keys;

    if (!g_file_test(path, G_FILE_TEST_IS_REGULAR) || !g_file_get_contents(path, &raw, &size, NULL))
        return NULL;
    text = g_utf8_make_valid(raw, (gssize)size);
    keys = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    lines = g_strsplit(text, "\n", -1);
    for (gsize i = 0; lines[i] != NULL; i++) {
        char *line = g_strstrip(lines[i]);
        char *eq;

        if (*line == '[') {
            inside = strcmp(line, "[Desktop Entry]") == 0;
        } else if (inside && *line != '#' && (eq = strchr(line, '=')) != NULL) {
            *eq = '\0';
            g_hash_table_replace(keys, g_strdup(g_strstrip(line)), g_strdup(g_strstrip(eq + 1)));
        }
    }
    if (g_hash_table_size(keys) == 0) {
        g_hash_table_destroy(keys);
        return NULL;
    }
    {
        g_autofree char *base = g_strndup(lang, strcspn(lang, "_"));
        const char *tries[] = { lang, base };

        for (gsize i = 0; i < G_N_ELEMENTS(tries); i++) {
            g_autofree char *key = g_strdup_printf("Name[%s]", tries[i]);
            const char *value = g_hash_table_lookup(keys, key);

            if (value != NULL && *value != '\0') {
                g_hash_table_replace(keys, g_strdup("Name"), g_strdup(value));
                break;
            }
        }
    }
    return keys;
}

static const char *get(GHashTable *keys, const char *key)
{
    const char *value = g_hash_table_lookup(keys, key);

    return value != NULL ? value : "";
}

static gboolean listed(const char *list, char *const *desktops)
{
    g_auto(GStrv) parts = g_strsplit(list, ";", -1);

    for (gsize i = 0; parts[i] != NULL; i++)
        if (*parts[i] != '\0' && g_strv_contains((const char *const *)desktops, parts[i]))
            return TRUE;
    return FALSE;
}

static gboolean shown(GHashTable *keys, char *const *desktops)
{
    const char *type = g_hash_table_lookup(keys, "Type");
    const char *only = get(keys, "OnlyShowIn");
    const char *try_exec = get(keys, "TryExec");
    g_autofree char *found = NULL;

    if ((type != NULL && strcmp(type, "Application") != 0) || *get(keys, "Name") == '\0' || *get(keys, "Exec") == '\0')
        return FALSE;
    if (g_ascii_strcasecmp(get(keys, "NoDisplay"), "true") == 0 || g_ascii_strcasecmp(get(keys, "Hidden"), "true") == 0)
        return FALSE;
    if (strspn(only, ";") != strlen(only) && !listed(only, desktops))
        return FALSE;
    if (listed(get(keys, "NotShowIn"), desktops))
        return FALSE;
    if (*try_exec == '\0')
        return TRUE;
    found = g_find_program_in_path(try_exec);
    return found != NULL;
}

/* Exec without the %f style field codes, one space between words. */
static char *command_of(GHashTable *keys)
{
    const char *exec = get(keys, "Exec");
    g_autoptr(GString) plain = g_string_new(NULL);
    g_autoptr(GString) out = g_string_new(NULL);

    for (const char *p = exec; *p != '\0'; p++) {
        if (*p == '%' && p[1] != '\0' && strchr("fFuUdDnNickvm", p[1]) != NULL)
            p++;
        else
            g_string_append_c(plain, *p);
    }
    g_string_replace(plain, "%%", "%", 0);
    for (const char *p = g_strstrip(plain->str); *p != '\0'; p++) {
        if (!g_ascii_isspace(*p))
            g_string_append_c(out, *p);
        else if (out->len > 0 && out->str[out->len - 1] != ' ')
            g_string_append_c(out, ' ');
    }
    if (g_ascii_strcasecmp(get(keys, "Terminal"), "true") == 0)
        g_string_prepend(out, "nema-open terminal -e ");
    return g_strdup(out->str);
}

static const Group *group_of(GHashTable *keys)
{
    g_auto(GStrv) categories = g_strsplit(get(keys, "Categories"), ";", -1);

    for (gsize i = 0; i < G_N_ELEMENTS(GROUPS); i++)
        if (g_strv_contains((const char *const *)categories, GROUPS[i].category))
            return &GROUPS[i];
    return &OTHER;
}

static void add_file(Build *build, const char *path, const char *ident)
{
    g_autoptr(GHashTable) keys = NULL;
    const Group *group;
    Menu *menu = NULL;
    App *app;
    const char *icon;

    if (!g_hash_table_add(build->seen, g_strdup(ident)))
        return;
    keys = read_entry(path, build->lang);
    if (keys == NULL || !shown(keys, build->desktops))
        return;
    group = group_of(keys);
    for (GList *l = build->menus; l != NULL && menu == NULL; l = l->next)
        if (strcmp(((Menu *)l->data)->group->title, group->title) == 0)
            menu = l->data;
    if (menu == NULL) {
        menu = g_new0(Menu, 1);
        menu->group = group;
        build->menus = g_list_append(build->menus, menu);
    }
    icon = get(keys, "Icon");
    app = g_new0(App, 1);
    app->name = g_strdup(get(keys, "Name"));
    app->icon = g_strdup(*icon != '\0' ? icon : "application-x-executable");
    app->command = command_of(keys);
    app->sort = g_utf8_strdown(app->name, -1);
    menu->apps = g_list_append(menu->apps, app);
}

static int by_string(gconstpointer a, gconstpointer b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

/* files of a folder in name order, then its sub-folders (links are not followed) */
static void walk(Build *build, const char *root, const char *relative)
{
    g_autofree char *path = g_build_filename(root, relative, NULL);
    g_autoptr(GDir) dir = g_dir_open(path, 0, NULL);
    g_autoptr(GPtrArray) files = g_ptr_array_new_with_free_func(g_free);
    g_autoptr(GPtrArray) folders = g_ptr_array_new_with_free_func(g_free);
    const char *name;
    gboolean top = relative == NULL || *relative == '\0'; /* the applications folder itself */

    if (dir == NULL)
        return;
    while ((name = g_dir_read_name(dir)) != NULL) {
        g_autofree char *full = g_build_filename(path, name, NULL);

        if (g_file_test(full, G_FILE_TEST_IS_DIR)) {
            if (!g_file_test(full, G_FILE_TEST_IS_SYMLINK))
                g_ptr_array_add(folders, g_strdup(name));
        } else if (g_str_has_suffix(name, ".desktop")) {
            g_ptr_array_add(files, g_strdup(name));
        }
    }
    g_ptr_array_sort(files, by_string);
    g_ptr_array_sort(folders, by_string);
    for (guint i = 0; i < files->len; i++) {
        const char *file = g_ptr_array_index(files, i);
        g_autofree char *full = g_build_filename(path, file, NULL);
        g_autofree char *ident = top ? g_strdup(file) : g_build_filename(relative, file, NULL);

        g_strdelimit(ident, G_DIR_SEPARATOR_S, '-');
        add_file(build, full, ident);
    }
    for (guint i = 0; i < folders->len; i++) {
        const char *folder = g_ptr_array_index(folders, i);
        g_autofree char *below = top ? g_strdup(folder) : g_build_filename(relative, folder, NULL);

        walk(build, root, below);
    }
}

static int by_title(gconstpointer a, gconstpointer b)
{
    const Menu *x = a, *y = b;
    int other = (x->group == &OTHER) - (y->group == &OTHER);

    return other != 0 ? other : g_ascii_strcasecmp(x->group->title, y->group->title);
}

static int by_name(gconstpointer a, gconstpointer b)
{
    return strcmp(((const App *)a)->sort, ((const App *)b)->sort);
}

static char *quoted(const char *text)
{
    GString *out = g_string_new(NULL);

    for (; *text != '\0'; text++)
        if (*text != '\\')
            g_string_append_c(out, *text == '"' ? '\'' : *text);
    return g_string_free(out, FALSE);
}

static const char *env(const char *name)
{
    const char *value = g_getenv(name);

    return value != NULL && *value != '\0' ? value : NULL;
}

char *nema_appmenu_build(void)
{
    Build build = { 0 };
    const char *locale = env("LC_ALL");
    const char *current = env("XDG_CURRENT_DESKTOP");
    g_autofree char *desktops = g_strconcat(current != NULL ? current : "Nema", ":Nema", NULL);
    g_autofree char *home = env("XDG_DATA_HOME") ? g_strdup(env("XDG_DATA_HOME"))
                            : g_build_filename(g_get_home_dir(), ".local", "share", NULL);
    g_autofree char *all = g_strconcat(home, ":", env("XDG_DATA_DIRS") ? env("XDG_DATA_DIRS")
                                       : "/usr/local/share:/usr/share", NULL);
    g_auto(GStrv) folders = g_strsplit(all, ":", -1);
    GString *out = g_string_new(NULL);

    if (locale == NULL)
        locale = env("LC_MESSAGES");
    if (locale == NULL)
        locale = env("LANG");
    if (locale == NULL)
        locale = "C";
    build.lang = g_strndup(locale, strcspn(locale, ".@"));
    build.desktops = g_strsplit(desktops, ":", -1);
    build.seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (gsize i = 0; folders[i] != NULL; i++) {
        g_autofree char *apps = NULL;

        if (*folders[i] == '\0')
            continue;
        apps = g_build_filename(folders[i], "applications", NULL);
        walk(&build, apps, "");
    }

    build.menus = g_list_sort(build.menus, by_title);
    for (GList *l = build.menus; l != NULL; l = l->next) {
        Menu *menu = l->data;

        g_string_append_printf(out, "menu \"%s\" %s {\n", menu->group->title, menu->group->icon);
        menu->apps = g_list_sort(menu->apps, by_name); /* stable */
        for (GList *a = menu->apps; a != NULL; a = a->next) {
            const App *app = a->data;
            g_autofree char *name = quoted(app->name);
            g_autofree char *icon = g_strdelimit(g_strdup(app->icon), " ", '-');

            g_string_append_printf(out, "    prog \"%s\" %s %s\n", name, icon, app->command);
        }
        g_string_append(out, "}\n");
        g_list_free_full(menu->apps, app_free);
    }
    g_list_free_full(build.menus, g_free);
    g_hash_table_destroy(build.seen);
    g_strfreev(build.desktops);
    g_free(build.lang);
    return g_string_free(out, FALSE);
}
