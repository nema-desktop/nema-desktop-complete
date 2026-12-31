/* nema-fix: safely repair common breakage of a Nema Desktop user setup.
 *
 * Usage: nema-fix [--dry-run] [--quiet]        (nema-doctor --fix runs this)
 * What it repairs (it never deletes anything of yours; replaced files are renamed *.bak):
 *   - missing ~/.config/nema files that Nema ships as defaults (config, keys, startup, ...)
 *   - default shortcuts added by newer Nema versions that your keys file lacks (appended)
 *   - a stale private copy of the Nema theme that hides the installed one
 *   - an IceWM theme setting that points to a theme which does not exist
 *   - the startup script losing its executable bit
 *   - the plain IceWM session showing on the login screen (only when run as root)
 * Env: NEMA_CONF, NEMA_SHARE (defaults dir), NEMA_THEME_DIRS (system theme dirs, ':' separated) */
#include "nema-common.h"

#include <gio/gio.h>
#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char USAGE[] =
    "nema-fix: safely repair common breakage of a Nema Desktop user setup.\n\n"
    "Usage: nema-fix [--dry-run] [--quiet]        (nema-doctor --fix runs this)\n";

static gboolean dry, quiet;
static int fixes;
static char *conf, *share;
static char **theme_dirs;

static void G_GNUC_PRINTF(1, 2) say(const char *format, ...)
{
    va_list args;
    g_autofree char *text = NULL;

    va_start(args, format);
    text = g_strdup_vprintf(format, args);
    va_end(args);
    fixes++;
    if (!quiet)
        printf("Repaired: %s\n", text);
}

static char *slurp(const char *path)
{
    char *text = NULL;

    g_file_get_contents(path, &text, NULL, NULL);
    return text;
}

static gboolean parent_ready(const char *path)
{
    g_autofree char *dir = g_path_get_dirname(path);

    return g_mkdir_with_parents(dir, 0755) == 0;
}

static int by_name(gconstpointer a, gconstpointer b)
{
    return strcmp(a, b);
}

static GList *names_in(const char *path)
{
    g_autoptr(GDir) dir = g_dir_open(path, 0, NULL);
    GList *names = NULL;
    const char *name;

    while (dir != NULL && (name = g_dir_read_name(dir)) != NULL)
        names = g_list_prepend(names, g_strdup(name));
    return g_list_sort(names, by_name);
}

static void restore(const char *source, const char *target)
{
    g_autoptr(GFile) from = g_file_new_for_path(source);
    g_autoptr(GFile) to = g_file_new_for_path(target);
    g_autofree char *shown = NULL;

    if (!g_file_test(source, G_FILE_TEST_IS_REGULAR) || g_file_test(target, G_FILE_TEST_EXISTS))
        return;
    if (!dry) {
        g_autoptr(GError) error = NULL;

        if (!parent_ready(target) || !g_file_copy(from, to, G_FILE_COPY_NONE, NULL, NULL, NULL, &error)) {
            fprintf(stderr, "nema-fix: cannot restore %s\n", target);
            return;
        }
    }
    if (g_str_has_prefix(target, g_get_home_dir()))
        shown = g_strconcat("~", target + strlen(g_get_home_dir()), NULL);
    else
        shown = g_strdup(target);
    say("missing %s restored from the defaults", shown);
}

static void ensure_defaults(void)
{
    static const char *const files[] = { "nema.conf", "dunstrc", "picom.conf" };
    g_autofree char *defaults = g_build_filename(share, "defaults", NULL);
    g_autofree char *icewm = g_build_filename(defaults, "icewm", NULL);
    g_autofree char *startup = g_build_filename(conf, "icewm", "startup", NULL);
    GList *names;

    if (!g_file_test(defaults, G_FILE_TEST_IS_DIR))
        return;
    for (gsize i = 0; i < G_N_ELEMENTS(files); i++) {
        g_autofree char *source = g_build_filename(defaults, files[i], NULL);
        g_autofree char *target = g_build_filename(conf, files[i], NULL);

        restore(source, target);
    }
    names = names_in(icewm);
    for (GList *l = names; l != NULL; l = l->next) {
        g_autofree char *source = g_build_filename(icewm, l->data, NULL);
        g_autofree char *target = g_build_filename(conf, "icewm", l->data, NULL);

        restore(source, target);
    }
    g_list_free_full(names, g_free);
    if (g_file_test(startup, G_FILE_TEST_IS_REGULAR) && access(startup, X_OK) != 0) {
        if (!dry && g_chmod(startup, 0755) != 0)
            return;
        say("startup script made executable");
    }
}

/* the key of a `key "..." command` line in lower case, or NULL */
static char *key_combo(const char *line)
{
    const char *p = line, *end;

    while (g_ascii_isspace(*p))
        p++;
    if (!g_str_has_prefix(p, "key") || !g_ascii_isspace(p[3]))
        return NULL;
    p += 3;
    while (g_ascii_isspace(*p))
        p++;
    if (*p != '"' || (end = strchr(p + 1, '"')) == NULL || end == p + 1)
        return NULL;
    return g_utf8_strdown(p + 1, end - p - 1);
}

static char **split_lines(const char *text)
{
    char **lines = g_strsplit(text, "\n", -1);

    for (gsize i = 0; lines[i] != NULL; i++)
        if (g_str_has_suffix(lines[i], "\r"))
            lines[i][strlen(lines[i]) - 1] = '\0';
    return lines;
}

static void merge_keys(void)
{
    g_autofree char *source_path = g_build_filename(share, "defaults", "icewm", "keys", NULL);
    g_autofree char *target_path = g_build_filename(conf, "icewm", "keys", NULL);
    g_autofree char *record = g_build_filename(conf, ".keys-offered", NULL);
    g_autofree char *source = slurp(source_path);
    g_autofree char *target = slurp(target_path);
    g_autofree char *before = slurp(record);
    g_autoptr(GHashTable) have = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    g_autoptr(GHashTable) offered = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    g_autoptr(GString) missing = g_string_new(NULL);
    g_auto(GStrv) source_lines = NULL, target_lines = NULL, before_lines = NULL;
    int count = 0;

    if (source == NULL || target == NULL)
        return;
    source_lines = split_lines(source);
    target_lines = split_lines(target);
    before_lines = split_lines(before != NULL ? before : "");
    for (gsize i = 0; target_lines[i] != NULL; i++) {
        char *combo = key_combo(target_lines[i]);

        if (combo != NULL)
            g_hash_table_add(have, combo);
    }
    /* shortcuts offered before are not added again: the user may have deleted them on purpose */
    for (gsize i = 0; before_lines[i] != NULL; i++)
        if (*before_lines[i] != '\0')
            g_hash_table_add(offered, g_strdup(before_lines[i]));
    for (gsize i = 0; source_lines[i] != NULL; i++) {
        g_autofree char *combo = key_combo(source_lines[i]);

        if (combo != NULL && !g_hash_table_contains(have, combo) && !g_hash_table_contains(offered, combo)) {
            g_string_append_printf(missing, "%s\n", source_lines[i]);
            count++;
        }
    }
    if (!dry) {
        g_autoptr(GString) all = g_string_new(NULL);
        GList *keys;

        for (gsize i = 0; source_lines[i] != NULL; i++) {
            char *combo = key_combo(source_lines[i]);

            if (combo != NULL)
                g_hash_table_add(offered, combo);
        }
        keys = g_list_sort(g_hash_table_get_keys(offered), by_name);
        for (GList *l = keys; l != NULL; l = l->next)
            g_string_append_printf(all, "%s%s", l == keys ? "" : "\n", (const char *)l->data);
        g_string_append_c(all, '\n');
        g_list_free(keys);
        g_file_set_contents(record, all->str, -1, NULL);
    }
    if (count == 0)
        return;
    if (!dry) {
        FILE *f = fopen(target_path, "a"); /* appended: the user's file keeps its mode and links */

        if (f == NULL)
            return;
        if (!g_str_has_suffix(target, "\n"))
            fputc('\n', f);
        fprintf(f, "\n# Added by nema-fix: new default shortcuts (edit or delete freely)\n%s", missing->str);
        if (fclose(f) != 0)
            return;
    }
    say("%d new default shortcut(s) added to icewm/keys", count);
}

static gboolean theme_exists(const char *value)
{
    g_autofree char *name = g_strndup(value, strcspn(value, "/"));
    g_autofree char *mine = g_build_filename(conf, "icewm", "themes", name, NULL);

    if (g_file_test(mine, G_FILE_TEST_IS_DIR))
        return TRUE;
    for (gsize i = 0; theme_dirs[i] != NULL; i++) {
        g_autofree char *path = g_build_filename(theme_dirs[i], name, NULL);

        if (*theme_dirs[i] != '\0' && g_file_test(path, G_FILE_TEST_IS_DIR))
            return TRUE;
    }
    return FALSE;
}

/* removes an old backup; links are removed, never followed */
static void remove_tree(const char *path)
{
    struct stat st;

    if (lstat(path, &st) != 0)
        return;
    if (S_ISDIR(st.st_mode)) {
        GList *names = names_in(path);

        for (GList *l = names; l != NULL; l = l->next) {
            g_autofree char *child = g_build_filename(path, l->data, NULL);

            remove_tree(child);
        }
        g_list_free_full(names, g_free);
    }
    (void)g_remove(path);
}

static gboolean differs_from(const char *mine, const char *installed)
{
    GList *names = names_in(installed);
    gboolean stale = FALSE;

    for (GList *l = names; l != NULL && !stale; l = l->next) {
        const char *name = l->data;
        g_autofree char *a = g_build_filename(mine, name, NULL);
        g_autofree char *b = g_build_filename(installed, name, NULL);
        g_autofree char *x = NULL, *y = NULL;
        gsize nx = 0, ny = 0;

        if (!(g_str_has_suffix(name, ".xpm") || g_str_has_suffix(name, ".theme")) || !g_file_test(a, G_FILE_TEST_IS_REGULAR))
            continue;
        g_file_get_contents(a, &x, &nx, NULL);
        g_file_get_contents(b, &y, &ny, NULL);
        stale = x == NULL || y == NULL || nx != ny || memcmp(x, y, nx) != 0;
    }
    g_list_free_full(names, g_free);
    return stale;
}

static void fix_theme(void)
{
    static const char *const names[] = { "Nema", "NemaLight" };
    g_autofree char *file = g_build_filename(conf, "icewm", "theme", NULL);
    g_autofree char *text = NULL;

    /* 1. a stale private copy of the Nema theme shadows the installed one */
    for (gsize i = 0; i < G_N_ELEMENTS(names); i++) {
        g_autofree char *mine = g_build_filename(conf, "icewm", "themes", names[i], NULL);
        g_autofree char *installed = NULL;

        for (gsize k = 0; theme_dirs[k] != NULL && installed == NULL; k++) {
            g_autofree char *path = g_build_filename(theme_dirs[k], names[i], NULL);

            if (*theme_dirs[k] != '\0' && g_file_test(path, G_FILE_TEST_IS_DIR))
                installed = g_steal_pointer(&path);
        }
        if (installed == NULL || !g_file_test(mine, G_FILE_TEST_IS_DIR) || !differs_from(mine, installed))
            continue;
        if (!dry) {
            g_autofree char *backup = g_strconcat(mine, ".bak", NULL);

            remove_tree(backup);
            if (g_rename(mine, backup) != 0)
                continue;
        }
        say("old private copy of theme %s moved to %s.bak (the installed theme is used)", names[i], names[i]);
    }
    /* 2. a theme setting that points nowhere */
    text = slurp(file);
    if (text != NULL) {
        g_autoptr(GRegex) re = g_regex_new("Theme\\s*=\\s*\"?([^\"\\n]+)\"?", G_REGEX_RAW, 0, NULL);
        g_autoptr(GMatchInfo) match = NULL;

        if (g_regex_match(re, text, 0, &match)) {
            g_autofree char *value = g_match_info_fetch(match, 1);

            g_strstrip(value);
            if (!theme_exists(value)) {
                if (!dry && !g_file_set_contents(file, "Theme=\"Nema/default.theme\"\n", -1, NULL))
                    return;
                say("theme %s does not exist; set back to Nema", value);
            }
        }
    }
}

static void sessions(void)
{
    g_autofree char *tool = g_find_program_in_path("nema-hide-wm-sessions");
    const char *status[] = { tool, "--status", NULL };
    const char *hide[] = { tool, "--hide", NULL };
    g_autofree char *out = NULL;

    if (tool == NULL || nema_run(status, 60, FALSE, &out, NULL) == 0)
        return;
    if (geteuid() == 0 && !dry) {
        nema_run(hide, 60, FALSE, NULL, NULL);
        say("plain IceWM session hidden from the login screen");
    } else if (!quiet) {
        puts("Needs root: sudo nema-hide-wm-sessions   (the login screen also offers IceWM)");
    }
}

int main(int argc, char **argv)
{
    const char *dir = g_getenv("NEMA_SHARE");
    const char *themes = g_getenv("NEMA_THEME_DIRS");

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            fputs(USAGE, stdout);
            return 0;
        }
        dry |= strcmp(argv[i], "--dry-run") == 0;
        quiet |= strcmp(argv[i], "--quiet") == 0;
    }
    conf = nema_conf_dir();
    share = g_strdup(dir != NULL && *dir != '\0' ? dir : "/usr/share/nema-desktop");
    theme_dirs = g_strsplit(themes != NULL && *themes != '\0' ? themes
                            : "/usr/share/icewm/themes:/usr/local/share/icewm/themes", ":", -1);
    ensure_defaults();
    merge_keys();
    fix_theme();
    sessions();
    if (fixes == 0 && !quiet)
        puts("Nothing to repair.");
    return 0;
}
