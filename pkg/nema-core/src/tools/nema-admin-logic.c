#include "nema-admin-logic.h"
#include "nema-common.h"
#include "nema-i18n.h"
#include "nema-words.h"

#include <stdint.h>
#include <glib/gstdio.h>
#include <pwd.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

G_DEFINE_QUARK(nema-admin-error, nema_admin_error)

static const char *const AGENT_NAMES[] = {
    "polkit-gnome-authentication-agent-1", "polkit-mate-authentication-agent-1", "xfce-polkit",
    "lxpolkit", "lxqt-policykit-agent", "polkit-kde-authentication-agent-1", "nema-polkit-agent", NULL
};
/* Only Nema's own programs (and plain xterm) are used by default. A program of another desktop is
 * used only when the user names it: NEMA_TERMINAL, NEMA_EDITOR in nema.conf. */
const char *const nema_admin_file_managers[] = { "nema-files", NULL };
const char *const nema_admin_terminals[] = { "hel-terminal", "helwan-terminal", "xterm", NULL };
const char *const nema_admin_editors[] = { NULL };

char *nema_admin_text(const char *english, const char *argument)
{
    g_autofree char *language = nema_language();
    char *translated = nema_translate(english, language, NULL);
    char *out;

    if (argument == NULL)
        return translated;
    out = nema_format(translated, &argument, 1);
    g_free(translated);
    return out != NULL ? out : nema_format(english, &argument, 1);
}

static gboolean fail(GError **error, int code, const char *english, const char *argument)
{
    g_autofree char *text = nema_admin_text(english, argument);

    g_set_error_literal(error, NEMA_ADMIN_ERROR, code, text);
    return FALSE;
}

/* $NAME and ${NAME} of known variables; others stay as written */
static char *expand(const char *text)
{
    GString *out = g_string_new(NULL);

    for (const char *p = text; *p != '\0'; p++) {
        if (*p == '$') {
            gboolean braces = p[1] == '{';
            const char *start = p + (braces ? 2 : 1), *end = start;
            g_autofree char *name = NULL;
            const char *value = NULL;

            while (g_ascii_isalnum(*end) || *end == '_')
                end++;
            if (end > start && (!braces || *end == '}')) {
                name = g_strndup(start, (gsize)(end - start));
                value = g_getenv(name);
            }
            if (value != NULL) {
                g_string_append(out, value);
                p = braces ? end : end - 1;
                continue;
            }
        }
        g_string_append_c(out, *p);
    }
    return g_string_free(out, FALSE);
}

char *nema_admin_setting(const char *name, const char *fallback)
{
    const char *environment = g_getenv(name);
    g_autofree char *dir = NULL, *path = NULL, *text = NULL, *value = NULL, *pattern = NULL;
    g_autoptr(GRegex) re = NULL;
    g_auto(GStrv) lines = NULL;

    if (environment != NULL)
        return g_strdup(environment);
    dir = nema_conf_dir();
    path = g_build_filename(dir, "nema.conf", NULL);
    value = g_strdup(fallback);
    pattern = g_strdup_printf("^\\s*(?:export\\s+)?%s=(?:\"([^\"]*)\"|'([^']*)'|(\\S*))", name);
    re = g_regex_new(pattern, G_REGEX_RAW, 0, NULL);
    if (re != NULL && g_file_get_contents(path, &text, NULL, NULL)) {
        lines = g_strsplit(text, "\n", -1);
        for (gsize i = 0; lines[i] != NULL; i++) {
            g_autoptr(GMatchInfo) match = NULL;

            if (!g_regex_match(re, lines[i], 0, &match))
                continue;
            for (int group = 1; group <= 3; group++) {
                int start = -1, end = -1;

                if (g_match_info_fetch_pos(match, group, &start, &end) && start >= 0) {
                    g_free(value);
                    value = g_strndup(lines[i] + start, (gsize)(end - start));
                    break;
                }
            }
        }
    }
    return expand(value);
}

int nema_admin_euid(void)
{
    const char *test = g_getenv("NEMA_ADMIN_EUID"); /* the override is for the tests */

    return test != NULL && *test != '\0' ? (int)g_ascii_strtoll(test, NULL, 10) : (int)geteuid();
}

static char *user_path(const char *path)
{
    if (path[0] == '~') {
        const char *slash = strchr(path, '/');
        gsize n = slash != NULL ? (gsize)(slash - path) : strlen(path);
        g_autofree char *who = g_strndup(path + 1, n - 1);
        const char *home = *who == '\0' ? g_get_home_dir() : NULL;

        if (*who != '\0') {
            const struct passwd *p = getpwnam(who);

            home = p != NULL ? p->pw_dir : NULL;
        }
        if (home != NULL)
            return g_strconcat(home, path + n, NULL);
    }
    return g_strdup(path);
}

static char *absolute(const char *path)
{
    g_autofree char *expanded = user_path(path);

    return g_canonicalize_filename(expanded, NULL);
}

/* the real path, also of a file that does not exist yet: links on the way are followed */
static char *real_path(const char *path, int depth)
{
    char *resolved = realpath(path, NULL);
    g_autofree char *link = NULL, *parent = NULL, *real_parent = NULL, *name = NULL;

    if (resolved != NULL) {
        char *copy = g_strdup(resolved);

        free(resolved);
        return copy;
    }
    if (path == NULL)
        return g_strdup("/");
    parent = g_path_get_dirname(path);
    if (depth > 40 || strcmp(parent, path) == 0)
        return g_canonicalize_filename(path, NULL);
    link = g_file_read_link(path, NULL);
    if (link != NULL) { /* a link to something that is not there: its target counts */
        g_autofree char *target = g_path_is_absolute(link) ? g_strdup(link) : g_build_filename(parent, link, NULL);

        return real_path(target, depth + 1);
    }
    real_parent = real_path(parent, depth + 1);
    name = g_path_get_basename(path);
    if (strcmp(name, "..") == 0)
        return g_path_get_dirname(real_parent);
    if (strcmp(name, ".") == 0)
        return g_steal_pointer(&real_parent);
    return g_build_filename(real_parent, name, NULL);
}

static char *resolved(const char *value)
{
    g_autofree char *expanded = user_path(value);
    g_autofree char *cwd = g_get_current_dir();
    g_autofree char *full = g_path_is_absolute(expanded) ? g_strdup(expanded)
                            : *expanded == '\0' ? g_strdup(cwd) : g_build_filename(cwd, expanded, NULL);

    return real_path(full, 0);
}

/* the absolute path of a program, or an error */
static char *program(const char *name, GError **error)
{
    if (strchr(name, '/') != NULL) {
        g_autofree char *path = absolute(name);

        if (g_file_test(path, G_FILE_TEST_IS_REGULAR) && access(path, X_OK) == 0)
            return g_steal_pointer(&path);
    } else {
        g_autofree char *found = g_find_program_in_path(name);

        if (found != NULL)
            return g_canonicalize_filename(found, NULL);
    }
    fail(error, 2, "Program not found: %s", name);
    return NULL;
}

char *nema_admin_first(const char *configured, const char *const *candidates)
{
    g_auto(GStrv) words = nema_split_words(configured != NULL ? configured : "");

    for (gsize i = 0; words != NULL && words[i] != NULL; i++) {
        char *path = program(words[i], NULL);

        if (path != NULL)
            return path;
    }
    for (gsize i = 0; candidates[i] != NULL; i++) {
        char *path = program(candidates[i], NULL);

        if (path != NULL)
            return path;
    }
    return NULL;
}

gboolean nema_agent_running(const char *proc, int uid)
{
    g_autoptr(GDir) dir = g_dir_open(proc, 0, NULL);
    const char *entry;

    while (dir != NULL && (entry = g_dir_read_name(dir)) != NULL) {
        g_autofree char *base = NULL, *path = NULL, *text = NULL;
        struct stat st;
        gsize size = 0, at = 0;

        if (entry[strspn(entry, "0123456789")] != '\0')
            continue;
        base = g_build_filename(proc, entry, NULL);
        path = g_build_filename(base, "cmdline", NULL);
        if (stat(base, &st) != 0 || (int)st.st_uid != uid || !g_file_get_contents(path, &text, &size, NULL))
            continue;
        for (int part = 0; part < 2 && at < size; part++) { /* the program, or the script an interpreter runs */
            g_autofree char *name = g_path_get_basename(text + at);

            if (g_strv_contains(AGENT_NAMES, name))
                return TRUE;
            at += strlen(text + at) + 1;
        }
    }
    return FALSE;
}

char **nema_admin_environment(void)
{
    static const char *const LANG_VARS[] = { "LANG", "LC_ALL", "LC_MESSAGES", "LANGUAGE", "NEMA_LANG" };
    GPtrArray *out = g_ptr_array_new();
    const char *display = g_getenv("DISPLAY");
    const char *given = g_getenv("XAUTHORITY");
    g_autofree char *xauth = g_strdup(given != NULL ? given : "");

    if (display != NULL && *display != '\0')
        g_ptr_array_add(out, g_strconcat("DISPLAY=", display, NULL));
    if (*xauth == '\0') {
        g_autofree char *fallback = g_build_filename(g_get_home_dir(), ".Xauthority", NULL);

        if (g_file_test(fallback, G_FILE_TEST_IS_REGULAR)) {
            g_free(xauth);
            xauth = g_steal_pointer(&fallback);
        }
    }
    if (*xauth != '\0') {
        g_autofree char *full = g_canonicalize_filename(xauth, NULL);

        g_ptr_array_add(out, g_strconcat("XAUTHORITY=", full, NULL));
    }
    for (gsize i = 0; i < G_N_ELEMENTS(LANG_VARS); i++) {
        const char *value = g_getenv(LANG_VARS[i]);

        if (value != NULL && *value != '\0')
            g_ptr_array_add(out, g_strdup_printf("%s=%s", LANG_VARS[i], value));
    }
    g_ptr_array_add(out, g_strdup("NO_AT_BRIDGE=1")); /* no accessibility bus warnings for the root program */
    g_ptr_array_add(out, NULL);
    return (char **)g_ptr_array_free(out, FALSE);
}

char **nema_admin_privileged(const char *const *argv, gboolean gui, int euid, GError **error)
{
    g_autofree char *pkexec = NULL, *env = NULL, *setting = NULL;
    g_auto(GStrv) variables = NULL;
    const char *display = g_getenv("DISPLAY");
    GPtrArray *out;

    if (euid == 0)
        return g_strdupv((char **)(uintptr_t)argv);
    pkexec = g_find_program_in_path("pkexec");
    if (pkexec == NULL) {
        fail(error, 3, "pkexec is not installed. Install polkit.", NULL);
        return NULL;
    }
    if (gui && (display == NULL || *display == '\0')) {
        fail(error, 3, "There is no graphical session (DISPLAY is not set).", NULL);
        return NULL;
    }
    out = g_ptr_array_new();
    env = g_find_program_in_path("env");
    g_ptr_array_add(out, g_strdup(pkexec));
    g_ptr_array_add(out, g_strdup(env != NULL ? env : "/usr/bin/env"));
    variables = nema_admin_environment();
    for (gsize i = 0; variables[i] != NULL; i++)
        g_ptr_array_add(out, g_strdup(variables[i]));
    setting = nema_admin_setting("NEMA_ADMIN_DBUS", "1");
    if (gui && strcmp(setting, "0") != 0) {
        char *dbus = g_find_program_in_path("dbus-run-session");

        if (dbus != NULL) { /* root programs get their own bus, never the user's */
            g_ptr_array_add(out, dbus);
            g_ptr_array_add(out, g_strdup("--"));
        }
    }
    for (gsize i = 0; argv[i] != NULL; i++)
        g_ptr_array_add(out, g_strdup(argv[i]));
    g_ptr_array_add(out, NULL);
    return (char **)g_ptr_array_free(out, FALSE);
}

/* ------------------------------------------------------------ what to run */

static char *folder_arg(const char *value, GError **error)
{
    g_autofree char *path = resolved(value);

    if (g_file_test(path, G_FILE_TEST_IS_DIR))
        return g_steal_pointer(&path);
    fail(error, 2, "Folder does not exist: %s", value);
    return NULL;
}

static char *file_arg(const char *value, GError **error)
{
    g_autofree char *path = resolved(value);
    g_autofree char *parent = g_path_get_dirname(path);
    struct stat st;

    if (stat(path, &st) == 0) {
        if (S_ISREG(st.st_mode))
            return g_steal_pointer(&path);
        fail(error, 2, "Not a regular file: %s", value);
    } else if (g_file_test(parent, G_FILE_TEST_IS_DIR)) {
        return g_steal_pointer(&path);
    } else {
        fail(error, 2, "Folder does not exist: %s", parent);
    }
    return NULL;
}

static void step_add(GPtrArray *plan, const char *first, char **rest)
{
    GPtrArray *argv = g_ptr_array_new();

    g_ptr_array_add(argv, g_strdup(first));
    for (gsize i = 0; rest != NULL && rest[i] != NULL; i++)
        g_ptr_array_add(argv, g_strdup(rest[i]));
    g_ptr_array_add(argv, NULL);
    g_ptr_array_add(plan, g_ptr_array_free(argv, FALSE));
}

/* every argument checked; NULL and error when one is refused */
static char **checked(const char *const *args, char *(*check)(const char *, GError **), GError **error)
{
    GPtrArray *out = g_ptr_array_new_with_free_func(g_free);

    for (gsize i = 0; args[i] != NULL; i++) {
        char *path = check(args[i], error);

        if (path == NULL) {
            g_ptr_array_unref(out);
            return NULL;
        }
        g_ptr_array_add(out, path);
    }
    g_ptr_array_add(out, NULL);
    g_ptr_array_set_free_func(out, NULL);
    return (char **)g_ptr_array_free(out, FALSE);
}

static gboolean plan_folders(GPtrArray *plan, char **folders, GError **error)
{
    g_autofree char *manager = nema_admin_first("", nema_admin_file_managers);

    if (manager == NULL)
        return fail(error, 2, "No file manager found.", NULL);
    step_add(plan, manager, folders);
    return TRUE;
}

static gboolean plan_edit(GPtrArray *plan, const char *const *args, GError **error)
{
    g_auto(GStrv) files = checked(args, file_arg, error);
    g_autofree char *configured = NULL, *editor = NULL;

    if (files == NULL)
        return FALSE;
    configured = nema_admin_setting("NEMA_EDITOR", "");
    editor = nema_admin_first(configured, nema_admin_editors);
    if (editor == NULL)
        return fail(error, 2, "No text editor is set. Put NEMA_EDITOR=\"program\" in nema.conf.", NULL);
    step_add(plan, editor, files);
    return TRUE;
}

static char *desktop_file(const char *target, GError **error)
{
    g_autofree char *name = NULL, *all = NULL, *home = NULL;
    g_auto(GStrv) dirs = NULL;
    const char *data_home = g_getenv("XDG_DATA_HOME"), *data_dirs = g_getenv("XDG_DATA_DIRS");

    if (strchr(target, '/') != NULL
        || (g_str_has_suffix(target, ".desktop") && g_file_test(target, G_FILE_TEST_IS_REGULAR))) {
        g_autofree char *path = absolute(target);

        if (g_file_test(path, G_FILE_TEST_IS_REGULAR))
            return g_steal_pointer(&path);
    } else {
        name = g_str_has_suffix(target, ".desktop") ? g_strdup(target) : g_strconcat(target, ".desktop", NULL);
        home = data_home != NULL && *data_home != '\0' ? g_strdup(data_home)
               : g_build_filename(g_get_home_dir(), ".local", "share", NULL);
        all = g_strconcat(home, ":", data_dirs != NULL && *data_dirs != '\0' ? data_dirs
                          : "/usr/local/share:/usr/share", NULL);
        dirs = g_strsplit(all, ":", -1);
        for (gsize i = 0; dirs[i] != NULL; i++) {
            g_autofree char *path = NULL;

            if (*dirs[i] == '\0')
                continue;
            path = g_build_filename(dirs[i], "applications", name, NULL);
            if (g_file_test(path, G_FILE_TEST_IS_REGULAR))
                return g_steal_pointer(&path);
        }
    }
    fail(error, 2, "Program not found: %s", target);
    return NULL;
}

/* keys of [Desktop Entry]; NULL when the file is not a well formed one */
static GHashTable *desktop_entry(const char *path)
{
    g_autofree char *text = NULL;
    g_auto(GStrv) lines = NULL;
    GHashTable *entry;
    gboolean section = FALSE, inside = FALSE, seen = FALSE, value_before = FALSE;

    if (!g_file_get_contents(path, &text, NULL, NULL) || !g_utf8_validate(text, -1, NULL))
        return NULL;
    entry = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    lines = g_strsplit(text, "\n", -1);
    for (gsize i = 0; lines[i] != NULL; i++) {
        gboolean indented = g_ascii_isspace(lines[i][0]);
        char *line = g_strstrip(lines[i]), *eq;

        if (*line == '\0' || *line == '#' || *line == ';')
            continue;
        if (indented && value_before)
            continue; /* the rest of a long value */
        value_before = FALSE;
        if (*line == '[' && strchr(line, ']') != NULL) {
            section = TRUE;
            inside = strncmp(line, "[Desktop Entry]", strlen("[Desktop Entry]")) == 0;
            seen |= inside;
        } else if (section && (eq = strchr(line, '=')) != NULL && eq != line) {
            *eq = '\0';
            value_before = TRUE;
            if (inside)
                g_hash_table_replace(entry, g_strdup(g_strchomp(line)), g_strdup(g_strstrip(eq + 1)));
        } else {
            seen = FALSE;
            break;
        }
    }
    if (!seen) {
        g_hash_table_destroy(entry);
        return NULL;
    }
    return entry;
}

/* The command of an Exec line. The placeholders are removed before the line is split, so that
 * a quoted "%c" stays as an empty argument. */
static char **app_words(const char *line)
{
    g_autoptr(GString) clean = g_string_new(NULL);
    char **words;

    for (const char *p = line; *p != '\0'; p++) {
        if (p[0] == '%' && p[1] == '%') {
            g_string_append_c(clean, '\x01');
            p++;
        } else if (p[0] == '%' && p[1] != '\0' && strchr("fFuUdDnNickvm", p[1]) != NULL) {
            p++;
        } else {
            g_string_append_c(clean, *p);
        }
    }
    words = nema_split_words(clean->str);
    for (gsize i = 0; words != NULL && words[i] != NULL; i++)
        g_strdelimit(words[i], "\x01", '%');
    return words;
}

static gboolean plan_app(GPtrArray *plan, const char *target, GError **error)
{
    g_autofree char *path = desktop_file(target, error);
    g_autoptr(GHashTable) entry = NULL;
    g_auto(GStrv) argv = NULL;
    const char *terminal, *try_exec, *exec;
    char *first;

    if (path == NULL)
        return FALSE;
    entry = desktop_entry(path);
    if (entry == NULL)
        return fail(error, 2, "Not a valid application file: %s", target);
    terminal = g_hash_table_lookup(entry, "Terminal");
    if (terminal != NULL && g_ascii_strcasecmp(terminal, "true") == 0)
        return fail(error, 2, "This application needs a terminal. Use: nema-admin terminal", NULL);
    try_exec = g_hash_table_lookup(entry, "TryExec");
    if (try_exec != NULL && *try_exec != '\0') {
        g_autofree char *found = program(try_exec, error);

        if (found == NULL)
            return FALSE;
    }
    exec = g_hash_table_lookup(entry, "Exec");
    argv = app_words(exec != NULL ? exec : "");
    if (argv == NULL || argv[0] == NULL)
        return fail(error, 2, argv == NULL ? "Exec: unclosed quote" : "Exec: empty", NULL);
    first = program(argv[0], error);
    if (first == NULL)
        return FALSE;
    step_add(plan, first, argv + 1);
    g_free(first);
    return TRUE;
}

static void step_free(gpointer data)
{
    g_strfreev(data);
}

GPtrArray *nema_admin_plan(const char *command, const char *const *args, GError **error)
{
    g_autoptr(GPtrArray) plan = g_ptr_array_new_with_free_func(step_free);
    guint n = g_strv_length((char **)(uintptr_t)args);
    gboolean ok = FALSE;

    if (strcmp(command, "files") == 0) {
        const char *const home[] = { g_get_home_dir(), NULL };

        if (n > 1) {
            fail(error, 2, "Usage: nema-admin files [FOLDER]", NULL);
        } else {
            g_auto(GStrv) folders = n == 1 ? checked(args, folder_arg, error) : g_strdupv((char **)(uintptr_t)home);

            ok = folders != NULL && plan_folders(plan, folders, error);
        }
    } else if (strcmp(command, "terminal") == 0) {
        if (n > 0) {
            fail(error, 2, "Usage: nema-admin terminal", NULL);
        } else {
            g_autofree char *configured = nema_admin_setting("NEMA_TERMINAL", "");
            g_autofree char *terminal = nema_admin_first(configured, nema_admin_terminals);

            if (terminal == NULL) {
                fail(error, 2, "No terminal found.", NULL);
            } else {
                step_add(plan, terminal, NULL);
                ok = TRUE;
            }
        }
    } else if (strcmp(command, "edit") == 0) {
        if (n == 0)
            fail(error, 2, "Usage: nema-admin edit FILE...", NULL);
        else
            ok = plan_edit(plan, args, error);
    } else if (strcmp(command, "open") == 0) {
        if (n == 0) {
            fail(error, 2, "Usage: nema-admin open PATH...", NULL);
        } else {
            g_autoptr(GPtrArray) folders = g_ptr_array_new(), files = g_ptr_array_new();

            for (gsize i = 0; args[i] != NULL; i++) {
                g_autofree char *path = resolved(args[i]);

                g_ptr_array_add(g_file_test(path, G_FILE_TEST_IS_DIR) ? folders : files, (gpointer)(uintptr_t)args[i]);
            }
            ok = TRUE;
            if (folders->len > 0) {
                g_auto(GStrv) real = NULL;

                g_ptr_array_add(folders, NULL);
                real = checked((const char *const *)folders->pdata, folder_arg, error);
                ok = real != NULL && plan_folders(plan, real, error);
            }
            if (ok && files->len > 0) {
                g_ptr_array_add(files, NULL);
                ok = plan_edit(plan, (const char *const *)files->pdata, error);
            }
        }
    } else if (strcmp(command, "app") == 0) {
        if (n != 1)
            fail(error, 2, "Usage: nema-admin app APP.desktop", NULL);
        else
            ok = plan_app(plan, args[0], error);
    } else if (strcmp(command, "run") == 0) {
        if (n == 0) {
            fail(error, 2, "Usage: nema-admin run PROGRAM [ARGUMENTS]", NULL);
        } else {
            g_autofree char *first = program(args[0], error);

            if (first != NULL) {
                step_add(plan, first, (char **)(uintptr_t)(args + 1));
                ok = TRUE;
            }
        }
    }
    return ok ? g_ptr_array_ref(plan) : NULL;
}
