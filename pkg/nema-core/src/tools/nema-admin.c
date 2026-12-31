/* nema-admin: open programs, folders and files with administrator rights (polkit / pkexec).
 *
 * Security: only DISPLAY, XAUTHORITY and the language variables reach the privileged program
 * (never PATH, LD_PRELOAD and friends); programs are resolved to absolute paths first; the
 * password window is the polkit one, so the full command is shown before you agree. */
#include "nema-admin-logic.h"
#include "nema-common.h"
#include "nema-words.h"

#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static const char SUMMARY[] = "nema-admin: open programs, folders and files with administrator rights (polkit / pkexec).";
static const char HELP[] =
    "\nUsage: nema-admin [--dry-run] [--no-agent-check] COMMAND [ARGUMENTS]\n\n"
    "  files [FOLDER]        the file manager as administrator (default folder: your home)\n"
    "  terminal              a terminal as administrator\n"
    "  edit FILE...          edit files with your editor (NEMA_EDITOR) as administrator\n"
    "  open PATH...          folders open in the file manager, files in the editor\n"
    "  app APP.desktop       run an application (a .desktop file, or its id such as my-app.desktop)\n"
    "  run PROGRAM [ARGS]    run any graphical program as administrator\n"
    "  check                 say whether administrator access can work on this system\n\n"
    "Every run is logged in ~/.cache/nema/admin.log. Switch the whole thing off with NEMA_ADMIN=0\n"
    "in ~/.config/nema/nema.conf.\n\n"
    "Exit status: 0 done, 2 wrong use or a bad argument, 3 the system cannot do it (no pkexec,\n"
    "no authentication agent, no graphical session), otherwise the status of the program.";

static const char *proc_dir(void)
{
    const char *test = g_getenv("NEMA_ADMIN_PROC"); /* the override is for the tests */

    return test != NULL && *test != '\0' ? test : "/proc";
}

static void notify(const char *body)
{
    g_autofree char *tool = g_find_program_in_path("notify-send");

    fprintf(stderr, "nema-admin: %s\n", body);
    if (tool != NULL) {
        g_autofree char *title = nema_admin_text("Administrator access", NULL);
        const char *argv[] = { "notify-send", "-a", "Nema", title, body, NULL };

        nema_run(argv, 10, FALSE, NULL, NULL);
    }
}

static void log_run(const char *const *argv)
{
    const char *test = g_getenv("NEMA_CACHE"), *xdg = g_getenv("XDG_CACHE_HOME");
    g_autofree char *dir = test != NULL && *test != '\0' ? g_strdup(test)
                           : xdg != NULL && *xdg != '\0' ? g_build_filename(xdg, "nema", NULL)
                           : g_build_filename(g_get_home_dir(), ".cache", "nema", NULL);
    g_autofree char *path = g_build_filename(dir, "admin.log", NULL);
    g_autofree char *words = nema_join_words(argv);
    g_autoptr(GDateTime) now = g_date_time_new_now_local();
    g_autofree char *stamp = g_date_time_format(now, "%F %T");
    FILE *f;

    if (g_mkdir_with_parents(dir, 0755) != 0 || (f = fopen(path, "ae")) == NULL)
        return;
    fprintf(f, "%s uid=%d %s\n", stamp, (int)getuid(), words);
    fclose(f);
}

/* make sure a password window can appear; start the Nema one when none runs */
static gboolean ensure_agent(void)
{
    const char *proc = proc_dir();
    g_autofree char *starter = NULL;

    if (nema_agent_running(proc, (int)getuid()))
        return TRUE;
    starter = g_find_program_in_path("nema-polkit-agent");
    if (starter != NULL) {
        char *argv[] = { starter, NULL };
        GPid pid = 0;

        if (g_spawn_async(NULL, argv, NULL, G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDOUT_TO_DEV_NULL
                          | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, &pid, NULL)) {
            gint64 deadline = g_get_monotonic_time() + 3 * G_USEC_PER_SEC;

            while (g_get_monotonic_time() < deadline) {
                int status = 0;

                if (nema_agent_running(proc, (int)getuid()))
                    return TRUE;
                if (waitpid(pid, &status, WNOHANG) != 0) /* it found no agent program and gave up */
                    break;
                g_usleep(100000);
            }
        }
        if (nema_agent_running(proc, (int)getuid())) /* it may have registered just as the loop ended */
            return TRUE;
    }
    return FALSE;
}

static int run_step(char **argv)
{
    int status = 0;
    g_autoptr(GError) error = NULL;

    fflush(stdout);
    if (!g_spawn_sync(NULL, argv, NULL, G_SPAWN_CHILD_INHERITS_STDIN | G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL,
                      &status, &error)) {
        fprintf(stderr, "nema-admin: %s\n", error->message);
        return 127;
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

static int execute(const GPtrArray *plan, gboolean dry_run, gboolean agent_check, GError **error)
{
    g_autoptr(GPtrArray) full = g_ptr_array_new();
    int status = 0;

    for (guint i = 0; i < plan->len; i++) { /* fail before the first prompt */
        char **argv = nema_admin_privileged((const char *const *)g_ptr_array_index(plan, i), TRUE,
                                            nema_admin_euid(), error);

        if (argv == NULL)
            break;
        g_ptr_array_add(full, argv);
    }
    if (full->len == plan->len && !dry_run && nema_admin_euid() != 0 && agent_check && !ensure_agent()) {
        g_autofree char *text = nema_admin_text("No authentication agent is running, so the password window cannot "
                                                "appear. Install polkit-gnome.", NULL);

        g_set_error_literal(error, NEMA_ADMIN_ERROR, 3, text);
    }
    for (guint i = 0; (error == NULL || *error == NULL) && i < full->len; i++) {
        char **argv = g_ptr_array_index(full, i);

        if (dry_run) {
            g_autofree char *words = nema_join_words((const char *const *)argv);

            puts(words);
        } else {
            int code;

            log_run((const char *const *)g_ptr_array_index(plan, i));
            code = run_step(argv);
            if (code == 127) { /* pkexec: could not authenticate or could not start the program */
                g_autofree char *text = nema_admin_text("Could not get administrator rights.", NULL);

                notify(text);
            }
            status = status != 0 ? status : code;
        }
    }
    for (guint i = 0; i < full->len; i++)
        g_strfreev(g_ptr_array_index(full, i));
    return status;
}

static void line(const char *tag, const char *label, const char *value)
{
    printf("  [%-8s] %s%s\n", tag, label, value);
}

static int check(void)
{
    g_autofree char *pkexec = g_find_program_in_path("pkexec");
    g_autofree char *starter = g_find_program_in_path("nema-polkit-agent");
    g_autofree char *terminal = nema_admin_setting("NEMA_TERMINAL", "");
    g_autofree char *editor = nema_admin_setting("NEMA_EDITOR", "");
    g_autofree char *enabled = nema_admin_setting("NEMA_ADMIN", "1");
    const char *display = g_getenv("DISPLAY");
    const struct {
        const char *label, *configured;
        const char *const *names;
    } programs[] = {
        { "file manager", "", nema_admin_file_managers },
        { "terminal", terminal, nema_admin_terminals },
        { "text editor", editor, nema_admin_editors },
    };
    int problems = 0;

    if (pkexec != NULL) {
        line("ok", "pkexec: ", pkexec);
    } else {
        line("MISSING", "pkexec (install polkit)", "");
        problems++;
    }
    if (nema_agent_running(proc_dir(), (int)getuid())) {
        line("ok", "authentication agent is running (password window)", "");
    } else if (starter != NULL) {
        line("info", "no authentication agent yet; nema-admin starts one when needed", "");
    } else {
        line("MISSING", "no authentication agent (install polkit-gnome)", "");
        problems++;
    }
    if (display != NULL && *display != '\0')
        line("ok", "graphical session: ", display);
    else
        line("info", "no graphical session in this shell (DISPLAY is not set)", "");
    for (gsize i = 0; i < G_N_ELEMENTS(programs); i++) {
        g_autofree char *found = nema_admin_first(programs[i].configured, programs[i].names);

        if (found != NULL)
            printf("  [%-8s] %s: %s\n", "ok", programs[i].label, found);
        else
            printf("  [%-8s] no %s found\n", "info", programs[i].label);
    }
    if (strcmp(enabled, "0") == 0)
        line("info", "switched off by NEMA_ADMIN=0", "");
    return problems != 0 ? 3 : 0;
}

int main(int argc, char **argv)
{
    static const char *const COMMANDS[] = { "files", "terminal", "edit", "open", "app", "run", NULL };
    gboolean dry_run = FALSE, agent_check = TRUE;
    g_autoptr(GError) error = NULL;
    g_autoptr(GPtrArray) plan = NULL;
    g_autofree char *enabled = NULL;
    int at = 1, status = 0;

    for (; at < argc && argv[at][0] == '-'; at++) {
        if (strcmp(argv[at], "--dry-run") == 0) {
            dry_run = TRUE;
        } else if (strcmp(argv[at], "--no-agent-check") == 0) {
            agent_check = FALSE;
        } else if (strcmp(argv[at], "-h") == 0 || strcmp(argv[at], "--help") == 0) {
            printf("%s\n%s\n", SUMMARY, HELP);
            return 0;
        } else {
            fprintf(stderr, "nema-admin: unknown option %s\n", argv[at]);
            return 2;
        }
    }
    if (at == argc) {
        puts(SUMMARY);
        return 2;
    }
    if (strcmp(argv[at], "check") == 0)
        return check();
    if (!g_strv_contains(COMMANDS, argv[at])) {
        fprintf(stderr, "nema-admin: unknown command %s (see nema-admin --help)\n", argv[at]);
        return 2;
    }
    enabled = nema_admin_setting("NEMA_ADMIN", "1");
    if (strcmp(enabled, "0") == 0) {
        g_autofree char *text = nema_admin_text("Administrator access is switched off (NEMA_ADMIN=0).", NULL);

        notify(text);
        return 3;
    }
    plan = nema_admin_plan(argv[at], (const char *const *)(argv + at + 1), &error);
    if (plan != NULL)
        status = execute(plan, dry_run, agent_check, &error);
    if (error != NULL) {
        notify(error->message);
        return error->code;
    }
    return status;
}
