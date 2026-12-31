/* Checks on what Nema ships: release consistency, independence from other desktops,
 * the login-session hiding script and the shortcuts. Run from pkg/nema-core: make test */
#include <glib.h>
#include <glib/gstdio.h>
#include <string.h>
#include <sys/wait.h>

static char *root;

#define P(...) g_build_filename(root, __VA_ARGS__, NULL)

static char *slurp(const char *path)
{
    char *text = NULL;
    GError *error = NULL;
    g_file_get_contents(path, &text, NULL, &error);
    g_assert_no_error(error);
    return text;
}

static void put(const char *path, const char *text, int mode)
{
    GError *error = NULL;
    g_file_set_contents(path, text, -1, &error);
    g_assert_no_error(error);
    g_assert_cmpint(g_chmod(path, mode), ==, 0);
}

static void has(const char *text, const char *part)
{
    if (!strstr(text, part))
        g_error("missing \"%s\"", part);
}

static void lacks(const char *text, const char *part)
{
    if (strstr(text, part))
        g_error("unexpected \"%s\"", part);
}

/* first capture group of a multi-line regular expression */
static char *grab(const char *text, const char *pattern)
{
    GRegex *re = g_regex_new(pattern, G_REGEX_MULTILINE, 0, NULL);
    GMatchInfo *match = NULL;
    if (!g_regex_match(re, text, 0, &match))
        g_error("no match for %s", pattern);
    char *out = g_match_info_fetch(match, 1);
    g_match_info_free(match);
    g_regex_unref(re);
    return out;
}

/* returns the exit status; env NULL means our own environment */
static int run(char **argv, char **env, char **out)
{
    char *std = NULL, *err = NULL;
    int status = 0;
    GError *error = NULL;
    g_spawn_sync(NULL, argv, env, G_SPAWN_SEARCH_PATH, NULL, NULL, &std, &err, &status, &error);
    g_assert_no_error(error);
    g_assert_true(WIFEXITED(status));
    if (out)
        *out = std;
    else
        g_free(std);
    g_free(err);
    return WEXITSTATUS(status);
}

static char *tmpdir(void)
{
    char *dir = g_dir_make_tmp("nema-test-XXXXXX", NULL);
    g_assert_nonnull(dir);
    return dir;
}

static void remove_tree(const char *dir)
{
    char *argv[] = { "rm", "-rf", "--", (char *)dir, NULL };
    run(argv, NULL, NULL);
}

/* ------------------------------------------------------------- release */

static void one_version(void)
{
    char *pkg = grab(slurp(P("PKGBUILD")), "^pkgver=(\\S+)");
    g_assert_cmpstr(grab(slurp(P("bin", "nema-launch")), "^NEMA_VERSION=\"([^\"]+)\""), ==, pkg);
    g_assert_true(g_str_has_prefix(slurp(P("README.md")), g_strconcat("# Nema Desktop ", pkg, NULL)));
    g_assert_cmpstr(grab(slurp(P("CHANGELOG.md")), "\\A(?s:.*?)\\n## (\\S+)"), ==, pkg);
}

static void component_versions(void)
{
    static const char *const files[][2] = {
        { "nema-panel/nema.h", "NEMA_VERSION \"([^\"]+)\"" },
        { "nema-session/include/nema.h", "NEMA_VERSION \"([^\"]+)\"" },
        { "nema-files/src/nema-files.h", "NF_VERSION \"([^\"]+)\"" },
        { "nema-start/src/app.h", "NEMA_START_VERSION \"([^\"]+)\"" },
        { "nema-core/bin/nema-launch", "^NEMA_VERSION=\"([^\"]+)\"" },
    };
    char *main_pkg = P("..", "..", "nema", "PKGBUILD");
    if (!g_file_test(main_pkg, G_FILE_TEST_EXISTS)) {
        g_test_skip("the whole source tree is not here");
        return;
    }
    char *version = grab(slurp(main_pkg), "^pkgver=(\\S+)");
    for (gsize i = 0; i < G_N_ELEMENTS(files); i++)
        g_assert_cmpstr(grab(slurp(P("..", files[i][0])), files[i][1]), ==, version);
}

static char **binaries(void)
{
    char *block = grab(slurp(P("Makefile")), "^BINS\\s*=((?:.*\\\\\\n)*.*)");
    return g_regex_split_simple("[\\s\\\\]+", g_strstrip(block), 0, 0);
}

static void shipped_files(void)
{
    char **bins = binaries();
    for (int i = 0; bins[i]; i++) {
        g_assert_cmpstr(bins[i], !=, "nema-session");   /* owned by another package */
        char *source = g_strconcat(bins[i], ".c", NULL);
        if (!g_file_test(P("bin", bins[i]), G_FILE_TEST_IS_REGULAR) &&
            !g_file_test(P("src", "tools", source), G_FILE_TEST_IS_REGULAR))
            g_error("%s is in BINS but has no source", bins[i]);
    }
    g_assert_false(g_file_test(P("bin", "nema-session"), G_FILE_TEST_EXISTS));
    g_assert_false(g_file_test(P("bin", "nema-settings"), G_FILE_TEST_EXISTS));
    g_assert_false(g_file_test(P("data", "applications", "nema-settings.desktop"), G_FILE_TEST_EXISTS));
    char *session = slurp(P("nema-desktop.desktop"));
    has(session, "Exec=nema-launch");
    has(session, "TryExec=nema-launch");

    GDir *dir = g_dir_open(P("bin"), 0, NULL);
    const char *name;
    while ((name = g_dir_read_name(dir)))
        if (g_file_test(P("bin", name), G_FILE_TEST_IS_REGULAR))
            lacks(slurp(P("bin", name)), "org.cinnamon");
    g_dir_close(dir);
}

/* -------------------------------------------------------- independence */

#define OTHERS "\\b(nemo|thunar|pcmanfm|dolphin|nautilus|caja)\\b"

static void scan(const char *folder, GRegex *others)
{
    GDir *dir = g_dir_open(folder, 0, NULL);
    g_assert_nonnull(dir);
    const char *name;
    while ((name = g_dir_read_name(dir))) {
        char *path = g_build_filename(folder, name, NULL);
        if (g_file_test(path, G_FILE_TEST_IS_DIR)) {
            static const char *const skip[] = { ".git", "tests", "assets", "build", NULL };
            if (!g_strv_contains(skip, name))
                scan(path, others);
        } else if (strcmp(name, "CHANGELOG.md") != 0 &&
                   !g_regex_match_simple("\\.(png|svg|xpm|zip|mo)$", name, 0, 0)) {
            char *text = NULL;
            if (g_file_get_contents(path, &text, NULL, NULL) && g_utf8_validate(text, -1, NULL) &&
                g_regex_match(others, text, 0, NULL))
                g_error("%s names another desktop's file manager", path);
            g_free(text);
        }
        g_free(path);
    }
    g_dir_close(dir);
}

static void no_other_desktop(void)
{
    GRegex *others = g_regex_new(OTHERS, G_REGEX_CASELESS, 0, NULL);
    scan(root, others);
    g_regex_unref(others);
    char *start = P("..", "nema-start", "src", "core.c");
    if (g_file_test(start, G_FILE_TEST_EXISTS))
        g_assert_false(g_regex_match_simple(OTHERS, slurp(start), 0, 0));
    char *pkg = slurp(P("PKGBUILD"));
    char *depends = grab(pkg, "(?s)(depends=\\(.*?)makedepends");
    has(depends, "'nema-files'");
    lacks(pkg, "nemo");
    lacks(slurp(P("bin", "nema-open")), "x-terminal-emulator");
}

/* runs `nema-open files` with only fake programs; returns what was started */
static char *open_files(const char *const *programs, int *status)
{
    char *tmp = tmpdir();
    char *ran = g_build_filename(tmp, "ran", NULL);
    for (int i = 0; programs[i]; i++)
        put(g_build_filename(tmp, programs[i], NULL),
            g_strdup_printf("#!/bin/sh\necho \"%s $*\" > \"%s\"\n", programs[i], ran), 0755);
    char *env[] = { g_strdup_printf("PATH=%s:/usr/bin:/bin", tmp), g_strdup_printf("HOME=%s", tmp),
                    g_strdup_printf("NEMA_CONF=%s", tmp), NULL };
    char *argv[] = { "/bin/sh", P("bin", "nema-open"), "files", "/some/where", NULL };
    *status = run(argv, env, NULL);
    char *text = g_file_test(ran, G_FILE_TEST_EXISTS) ? g_strstrip(slurp(ran)) : NULL;
    remove_tree(tmp);
    return text;
}

static void file_manager(void)
{
    const char *const ours[] = { "nema-files", NULL };
    const char *const others[] = { "nemo", "thunar", "pcmanfm", "dolphin", NULL };
    int status;
    g_assert_cmpstr(open_files(ours, &status), ==, "nema-files /some/where");
    g_assert_cmpint(status, ==, 0);
    g_assert_null(open_files(others, &status));
    g_assert_cmpint(status, ==, 1);
}

static void admin_actions(void)
{
    static const char *const want[][4] = {   /* file, Exec, Selection, Folder */
        { "nema-admin-open.action", "nema-admin files %f", "one", "yes" },
        { "nema-admin-here.action", "nema-admin files %d", "none", NULL },
        { "nema-admin-edit.action", "nema-admin edit %F", "any", "no" },
    };
    GDir *dir = g_dir_open(P("data", "nema-files-actions"), 0, NULL);
    const char *name;
    int count = 0;
    while ((name = g_dir_read_name(dir)))
        count += g_str_has_suffix(name, ".action");
    g_dir_close(dir);
    g_assert_cmpint(count, ==, 3);
    for (gsize i = 0; i < G_N_ELEMENTS(want); i++) {
        char *text = slurp(P("data", "nema-files-actions", want[i][0]));
        g_assert_cmpstr(grab(text, "^Exec=(.*)$"), ==, want[i][1]);
        g_assert_cmpstr(grab(text, "^Selection=(.*)$"), ==, want[i][2]);
        if (want[i][3])
            g_assert_cmpstr(grab(text, "^Folder=(.*)$"), ==, want[i][3]);
        g_assert_cmpstr(grab(text, "^TryExec=(.*)$"), ==, "nema-admin");
        has(text, "\nName[ar]=");
    }
}

/* ------------------------------------------------- hiding WM sessions */

#define ICEWM "[Desktop Entry]\nName=IceWM Session\nComment=Ice Window Manager\n" \
              "Exec=icewm-session\nTryExec=icewm-session\nType=Application\n"
#define NEMA "[Desktop Entry]\nName=Nema Desktop\nExec=nema-launch\nType=Application\nDesktopNames=Nema;IceWM\n"
#define OPENBOX "[Desktop Entry]\nName=Openbox\nExec=openbox-session\nType=Application\n"

static char *sessions;

static int hide(const char *arg, char **out)
{
    char **env = g_environ_setenv(g_get_environ(), "NEMA_XSESSIONS_DIR", sessions, TRUE);
    char *argv[] = { P("bin", "nema-hide-wm-sessions"), (char *)arg, NULL };
    int status = run(argv, env, out);
    g_strfreev(env);
    return status;
}

static void session_put(const char *name, const char *text)
{
    put(g_build_filename(sessions, name, NULL), text, 0644);
}

static char *session_get(const char *name)
{
    return slurp(g_build_filename(sessions, name, NULL));
}

static int occurrences(const char *text, const char *part)
{
    int n = 0;
    for (const char *p = text; (p = strstr(p, part)); p += strlen(part))
        n++;
    return n;
}

static void hides_icewm_only(void)
{
    sessions = tmpdir();
    session_put("icewm-session.desktop", ICEWM);
    session_put("icewm.desktop", "[Desktop Entry]\nName=IceWM\nExec=/usr/bin/icewm\n"
                                 "TryExec=/usr/bin/icewm\nType=Application\n");
    session_put("nema-desktop.desktop", NEMA);
    session_put("openbox.desktop", OPENBOX);
    hide(NULL, NULL);
    has(session_get("icewm-session.desktop"), "NoDisplay=true");
    has(session_get("icewm-session.desktop"), "Hidden=true");
    has(session_get("icewm.desktop"), "NoDisplay=true");
    has(session_get("icewm.desktop"), "Hidden=true");
    g_assert_cmpstr(session_get("nema-desktop.desktop"), ==, NEMA);
    g_assert_cmpstr(session_get("openbox.desktop"), ==, OPENBOX);
    remove_tree(sessions);
}

static void hide_and_restore(void)
{
    static const char *const originals[] = {
        ICEWM,
        ICEWM "NoDisplay=false\nHidden=false\n",   /* existing flags */
        ICEWM "NoDisplay=true\n",                  /* hidden by someone else: left alone */
    };
    for (gsize i = 0; i < G_N_ELEMENTS(originals); i++) {
        sessions = tmpdir();
        session_put("icewm-session.desktop", originals[i]);
        hide(NULL, NULL);
        char *once = session_get("icewm-session.desktop");
        if (i == 2)
            g_assert_cmpstr(once, ==, originals[i]);
        g_assert_cmpint(occurrences(once, "\nNoDisplay=true"), ==, 1);
        lacks(once, "\nNoDisplay=false");
        char *out = NULL;
        hide(NULL, &out);                           /* idempotent */
        g_assert_cmpstr(session_get("icewm-session.desktop"), ==, once);
        if (i == 0)
            has(out, "already hidden");
        hide("--restore", NULL);
        g_assert_cmpstr(session_get("icewm-session.desktop"), ==, originals[i]);
        remove_tree(sessions);
    }
}

static void hide_edge_cases(void)
{
    sessions = tmpdir();
    session_put("icewm-session.desktop", ICEWM);
    hide(NULL, NULL);
    session_put("icewm-session.desktop", ICEWM);    /* the package rewrote its file */
    hide(NULL, NULL);
    has(session_get("icewm-session.desktop"), "NoDisplay=true");

    session_put("icewm-session.desktop", ICEWM);
    session_put("nema-desktop.desktop", NEMA);
    char *out = NULL;
    g_assert_cmpint(hide("--status", &out), ==, 1);
    has(out, "VISIBLE");
    hide(NULL, NULL);
    g_assert_cmpint(hide("--status", &out), ==, 0);
    has(out, "hidden");

    char *no_newline = g_strndup(ICEWM, strlen(ICEWM) - 1);
    session_put("icewm-session.desktop", no_newline);
    hide(NULL, NULL);
    hide("--restore", NULL);
    g_assert_cmpstr(g_strchomp(session_get("icewm-session.desktop")), ==, no_newline);
    remove_tree(sessions);

    sessions = "/nonexistent-nema-test";
    g_assert_cmpint(hide(NULL, NULL), ==, 0);
}

/* ------------------------------------------------ shortcuts and tools */

static void cancel_never_powers_off(void)
{
    char *tmp = tmpdir();
    char *log = g_build_filename(tmp, "log", NULL);
    put(g_build_filename(tmp, "xmessage", NULL), "#!/bin/sh\nexit 1\n", 0755);
    put(g_build_filename(tmp, "systemctl", NULL), g_strdup_printf("#!/bin/sh\necho \"$@\" >>%s\n", log), 0755);
    char **env = g_environ_unsetenv(g_get_environ(), "NEMA_YES");
    env = g_environ_setenv(env, "PATH", g_strconcat(tmp, ":", g_getenv("PATH"), NULL), TRUE);
    static const char *const actions[] = { "reboot", "poweroff" };
    for (int i = 0; i < 2; i++) {
        char *argv[] = { "sh", P("bin", "nema-power"), (char *)actions[i], NULL };
        g_assert_cmpint(run(argv, env, NULL), !=, 0);
    }
    g_assert_false(g_file_test(log, G_FILE_TEST_EXISTS));
    g_strfreev(env);
    remove_tree(tmp);

    char *panel = P("..", "nema-panel", "power.c");
    if (g_file_test(panel, G_FILE_TEST_EXISTS)) {
        char *src = slurp(panel);
        has(src, "str_copy(out, n, \"nema-power reboot --yes\"); return true;");
        has(src, "str_copy(out, n, \"nema-power poweroff --yes\"); return true;");
        lacks(src, "chain_add(out, n, \"nema-power reboot");
        lacks(src, "chain_add(out, n, \"nema-power poweroff");
    }
}

static void task_manager_entry(void)
{
    has(slurp(P("data", "defaults", "icewm", "keys")), "key \"Ctrl+Shift+Escape\" nema-taskmgr");
    char *entry = slurp(P("data", "applications", "nema-taskmgr.desktop"));
    has(entry, "Exec=nema-taskmgr");
    has(entry, "TryExec=nema-taskmgr");
    has(entry, "Categories=System;Monitor;");
    has(entry, "Name[ar]=");
}

static int placeholders(const char *text)
{
    return occurrences(text, "%s");
}

static void task_manager_arabic(void)
{
    GHashTable *table = g_hash_table_new(g_str_hash, g_str_equal);
    char **lines = g_strsplit(slurp(P("data", "i18n", "ar.tsv")), "\n", -1);
    for (int i = 0; lines[i]; i++) {
        char *tab = strchr(lines[i], '\t');
        if (lines[i][0] != '#' && tab) {
            *tab = '\0';
            g_hash_table_insert(table, lines[i], tab + 1);
        }
    }
    char *code = slurp(P("src", "tools", "nema-taskmgr.c"));
    static const char *const patterns[] = { "\\btr\\(\"((?:[^\"\\\\]|\\\\.)*)\",", "add_column\\(\"([^\"]+)\"" };
    int found = 0;
    for (gsize p = 0; p < G_N_ELEMENTS(patterns); p++) {
        GRegex *re = g_regex_new(patterns[p], 0, 0, NULL);
        GMatchInfo *match = NULL;
        g_regex_match(re, code, 0, &match);
        for (; g_match_info_matches(match); g_match_info_next(match, NULL)) {
            char *text = g_match_info_fetch(match, 1);
            if (p == 1 && strcmp(text, "PID") == 0)
                continue;
            const char *arabic = g_hash_table_lookup(table, text);
            if (!arabic)
                g_error("no Arabic for: %s", text);
            g_assert_cmpint(placeholders(text), ==, placeholders(arabic));
            found++;
        }
        g_match_info_free(match);
        g_regex_unref(re);
    }
    g_assert_cmpint(found, >, 10);
}

static void install_ships_tools(void)
{
    char *dest = tmpdir();
    char *argv[] = { "make", "-C", root, g_strconcat("DESTDIR=", dest, NULL), "PREFIX=/usr", "install", NULL };
    g_assert_cmpint(run(argv, NULL, NULL), ==, 0);
    static const char *const files[] = {
        "usr/bin/nema-edge-snap", "usr/bin/nema-taskmgr", "usr/share/applications/nema-taskmgr.desktop",
        "usr/share/nema/autostart/nema-edge-snap.desktop",
    };
    for (gsize i = 0; i < G_N_ELEMENTS(files); i++)
        g_assert_true(g_file_test(g_build_filename(dest, files[i], NULL), G_FILE_TEST_EXISTS));
    remove_tree(dest);
}

/* ------------------------------------------ tests that run built tools */

static void new_shortcuts_reach_old_users_once(void)
{
    char *d = tmpdir();
    char *share = g_build_filename(d, "share", NULL), *conf = g_build_filename(d, "conf", NULL);
    char *share_wm = g_build_filename(share, "defaults", "icewm", NULL);
    char *conf_wm = g_build_filename(conf, "icewm", NULL);
    g_assert_cmpint(g_mkdir_with_parents(share_wm, 0755), ==, 0);
    g_assert_cmpint(g_mkdir_with_parents(conf_wm, 0755), ==, 0);
    char *keys = g_build_filename(conf_wm, "keys", NULL);
    put(g_build_filename(share_wm, "keys", NULL),
        "key \"Super+e\" nema-files\nkey \"Super+v\" nema-clipboard show\n", 0644);
    put(keys, "key \"Super+e\" my-own-program\n", 0644);
    char **env = g_environ_setenv(g_get_environ(), "NEMA_CONF", conf, TRUE);
    env = g_environ_setenv(env, "NEMA_SHARE", share, TRUE);
    char *argv[] = { P("build", "bin", "nema-fix"), "--quiet", NULL };

    g_assert_cmpint(run(argv, env, NULL), ==, 0);
    has(slurp(keys), "my-own-program");
    has(slurp(keys), "Super+v");
    put(keys, "key \"Super+e\" my-own-program\n", 0644);    /* the user removes Super+v */
    g_assert_cmpint(run(argv, env, NULL), ==, 0);
    lacks(slurp(keys), "Super+v");
    g_strfreev(env);
    remove_tree(d);
}

/* a private nema-autostart setup holding one component */
typedef struct { char *tmp, *bin, *components, **env; } Plan;

static Plan plan_new(const char *component)
{
    Plan p = { tmpdir(), NULL, NULL, NULL };
    p.bin = g_build_filename(p.tmp, "bin", NULL);
    p.components = g_build_filename(p.tmp, "nema", NULL);
    g_assert_cmpint(g_mkdir_with_parents(p.bin, 0755), ==, 0);
    g_assert_cmpint(g_mkdir_with_parents(p.components, 0755), ==, 0);
    put(g_build_filename(p.components, component, NULL), slurp(P("data", "autostart", component)), 0644);
    const char *const vars[][2] = {
        { "PATH", p.bin }, { "XDG_CURRENT_DESKTOP", "Nema:IceWM" },
        { "XDG_CONFIG_DIRS", g_build_filename(p.tmp, "etc", NULL) },
        { "XDG_CONFIG_HOME", g_build_filename(p.tmp, "home", NULL) },
        { "NEMA_COMPONENTS_DIR", p.components },
        { "XDG_CACHE_HOME", g_build_filename(p.tmp, "cache", NULL) },
    };
    for (gsize i = 0; i < G_N_ELEMENTS(vars); i++)
        p.env = g_environ_setenv(p.env, vars[i][0], vars[i][1], TRUE);
    return p;
}

/* TRUE when the component would be started; *why gets the reason column */
static gboolean verdict(const Plan *p, const char *id, char **why)
{
    char *argv[] = { P("build", "bin", "nema-autostart"), "--list", NULL };
    char *out = NULL;
    g_assert_cmpint(run(argv, p->env, &out), ==, 0);
    char **lines = g_strsplit(out, "\n", -1);
    for (int i = 0; lines[i]; i++) {
        char **words = g_regex_split_simple("\\s+", g_strstrip(lines[i]), 0, 0);
        guint n = g_strv_length(words);
        if (n > 1 && strcmp(words[1], id) == 0) {
            if (why)
                *why = g_strjoinv(" ", words + MIN(n, 6));
            return strcmp(words[0], "start") == 0;
        }
    }
    g_error("%s is not listed", id);
}

static void fake_program(const Plan *p, const char *name)
{
    put(g_build_filename(p->bin, name, NULL), "#!/bin/sh\n", 0755);
}

static void edge_snap_only_in_nema_and_can_be_disabled(void)
{
    Plan p = plan_new("nema-edge-snap.desktop");
    fake_program(&p, "nema-edge-snap");
    g_assert_true(verdict(&p, "nema-edge-snap", NULL));
    p.env = g_environ_setenv(p.env, "NEMA_DISABLE", "edge-snap", TRUE);
    g_assert_false(verdict(&p, "nema-edge-snap", NULL));
    p.env = g_environ_setenv(p.env, "NEMA_DISABLE", "", TRUE);
    p.env = g_environ_setenv(p.env, "XDG_CURRENT_DESKTOP", "XFCE", TRUE);
    g_assert_false(verdict(&p, "nema-edge-snap", NULL));
    remove_tree(p.tmp);
}

static void nema_files_draws_the_desktop(void)
{
    Plan p = plan_new("nema-desktop-icons.desktop");
    char *why = NULL;
    g_assert_false(verdict(&p, "nema-desktop-icons", &why));    /* nema-files is missing */
    has(why, "nema-files");
    fake_program(&p, "nema-files");
    g_assert_true(verdict(&p, "nema-desktop-icons", NULL));
    has(slurp(g_build_filename(p.components, "nema-desktop-icons.desktop", NULL)),
        "\nExec=nema-files --desktop\n");
    char *argv[] = { P("build", "bin", "nema-autostart"), "--provides", "desktop-icons", NULL };
    g_assert_cmpint(run(argv, p.env, NULL), ==, 0);
    remove_tree(p.tmp);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    root = g_canonicalize_filename(".", NULL);
    g_test_add_func("/release/one-version", one_version);
    g_test_add_func("/release/component-versions", component_versions);
    g_test_add_func("/release/shipped-files", shipped_files);
    g_test_add_func("/independence/no-other-desktop", no_other_desktop);
    g_test_add_func("/independence/file-manager", file_manager);
    g_test_add_func("/independence/admin-actions", admin_actions);
    g_test_add_func("/sessions/hides-icewm-only", hides_icewm_only);
    g_test_add_func("/sessions/hide-and-restore", hide_and_restore);
    g_test_add_func("/sessions/edge-cases", hide_edge_cases);
    g_test_add_func("/extras/cancel-never-powers-off", cancel_never_powers_off);
    g_test_add_func("/features/task-manager-entry", task_manager_entry);
    g_test_add_func("/features/task-manager-arabic", task_manager_arabic);
    g_test_add_func("/features/install", install_ships_tools);
    g_test_add_func("/tools/new-shortcuts-once", new_shortcuts_reach_old_users_once);
    g_test_add_func("/tools/edge-snap", edge_snap_only_in_nema_and_can_be_disabled);
    g_test_add_func("/tools/desktop-icons", nema_files_draws_the_desktop);
    return g_test_run();
}
