/* nema-autostart: the component manager of the Nema session.
 *
 * Every part of the desktop is a "component": a standard XDG autostart file, read from
 * /usr/share/nema/autostart, /etc/xdg/autostart and ~/.config/autostart (a later file with
 * the same name wins). Besides the standard keys a component may use X-Nema-Provides
 * (one component per capability runs: the highest X-Nema-Priority), X-Nema-Phase (start
 * order) and X-Nema-Restart (restart it if it exits, with a back-off). */
#include "nema-autostart-logic.h"
#include "nema-common.h"

#include <fcntl.h>
#include <glib/gstdio.h>
#include <json-glib/json-glib.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static const char USAGE[] =
    "Usage:\n"
    "    nema-autostart --supervise     start the components and keep them running\n"
    "    nema-autostart --list          show what would be started, and why not\n"
    "    nema-autostart --status        show what is running now\n"
    "    nema-autostart --provides CAP  exit status 0 when a component of CAP would start\n";

static char *cache_dir(void)
{
    const char *cache = g_getenv("XDG_CACHE_HOME");

    if (cache != NULL && *cache != '\0')
        return g_build_filename(cache, "nema", NULL);
    return g_build_filename(g_get_home_dir(), ".cache", "nema", NULL);
}

/* ----------------------------------------------------- the real world */

static void new_session(gpointer data)
{
    (void)data;
    (void)setsid();
}

static pid_t spawn(const NemaComponent *comp, void *data, GError **error)
{
    FILE *log = data;
    GPtrArray *argv = g_ptr_array_new_with_free_func(g_free);
    g_autofree char *delay = g_strdup_printf("%d", comp->delay);
    int null = open("/dev/null", O_RDONLY | O_CLOEXEC);
    GPid pid = 0;

    if (comp->delay > 0) {
        const char *const wrap[] = { "sh", "-c", "sleep \"$1\"; shift; exec \"$@\"", "sh", delay };

        for (gsize i = 0; i < G_N_ELEMENTS(wrap); i++)
            g_ptr_array_add(argv, g_strdup(wrap[i]));
    }
    for (gsize i = 0; comp->argv[i] != NULL; i++)
        g_ptr_array_add(argv, g_strdup(comp->argv[i]));
    g_ptr_array_add(argv, NULL);
    fflush(log);
    if (!g_spawn_async_with_fds(NULL, (char **)argv->pdata, NULL, G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_SEARCH_PATH,
                                new_session, NULL, &pid, null, fileno(log), fileno(log), error))
        pid = 0;
    if (null >= 0)
        close(null);
    g_ptr_array_unref(argv);
    return pid;
}

static gboolean ended(pid_t pid, void *data, int *code)
{
    int status = 0;
    pid_t got = waitpid(pid, &status, WNOHANG);

    (void)data;
    if (got == 0)
        return FALSE;
    *code = got < 0 ? 0 : WIFEXITED(status) ? WEXITSTATUS(status) : WIFSIGNALED(status) ? -WTERMSIG(status) : 0;
    return TRUE;
}

static double monotonic(void *data)
{
    (void)data;
    return (double)g_get_monotonic_time() / G_USEC_PER_SEC;
}

static void write_log(const char *text, void *data)
{
    g_autoptr(GDateTime) now = g_date_time_new_now_local();
    g_autofree char *stamp = g_date_time_format(now, "%F %T");

    fprintf(data, "%s nema-autostart: %s\n", stamp, text);
    fflush(data);
}

static void write_status(const char *folder, const char *status)
{
    g_autofree char *path = g_build_filename(folder, "components.json", NULL);

    g_file_set_contents(path, status, -1, NULL); /* replaced in one step */
}

static gboolean session_alive(void)
{
    const char *word = g_getenv("NEMA_SESSION_PROCESS");
    g_autofree char *uid = g_strdup_printf("%d", (int)getuid());
    const char *argv[] = { "pgrep", "-u", uid, "-x", word != NULL ? word : "icewm-session", NULL };

    if (word != NULL && *word == '\0')
        return TRUE;
    return nema_run(argv, 10, FALSE, NULL, NULL) == 0;
}

static int supervise(void)
{
    g_autofree char *folder = cache_dir();
    g_autofree char *log_path = g_build_filename(folder, "apps.log", NULL);
    g_autoptr(GPtrArray) components = NULL;
    g_autoptr(GPtrArray) plan = NULL;
    g_autofree char *last = NULL;
    NemaHost host = { spawn, ended, monotonic, write_log, NULL };
    NemaRunner *runner;
    FILE *log;
    int gone = 0;

    if (g_mkdir_with_parents(folder, 0755) != 0 || (log = fopen(log_path, "ae")) == NULL) {
        fprintf(stderr, "nema-autostart: cannot write %s\n", log_path);
        return 1;
    }
    host.data = log;
    runner = nema_runner_new(&host);
    components = nema_components_collect();
    plan = nema_components_plan(components);
    for (guint i = 0; i < plan->len; i++) {
        const NemaStep *s = g_ptr_array_index(plan, i);

        nema_runner_add(runner, s);
        if (!s->start && strcmp(s->reason, "hidden") != 0 && strcmp(s->reason, "disabled in its file") != 0
            && !g_str_has_prefix(s->reason, "only for") && !g_str_has_prefix(s->reason, "not for")) {
            g_autofree char *text = g_strdup_printf("skipped %s: %s", s->comp->id, s->reason);

            write_log(text, log);
        }
    }
    last = nema_runner_status(runner);
    write_status(folder, last);
    for (;;) {
        char *status;

        g_usleep(G_USEC_PER_SEC);
        nema_runner_tick(runner);
        status = nema_runner_status(runner);
        if (strcmp(status, last) != 0) {
            write_status(folder, status);
            g_free(last);
            last = status;
        } else {
            g_free(status);
        }
        gone = session_alive() ? 0 : gone + 1;
        if (gone >= 3) {
            write_log("the session ended; stopping", log);
            break;
        }
    }
    nema_runner_free(runner);
    fclose(log);
    return 0;
}

static int by_string(gconstpointer a, gconstpointer b)
{
    return strcmp(a, b);
}

static const char *text_member(JsonObject *o, const char *name)
{
    JsonNode *node = json_object_get_member(o, name);
    const char *text = node != NULL && JSON_NODE_HOLDS_VALUE(node) ? json_node_get_string(node) : NULL;

    return text != NULL ? text : "";
}

static gint64 int_member(JsonObject *o, const char *name)
{
    JsonNode *node = json_object_get_member(o, name);

    return node != NULL && JSON_NODE_HOLDS_VALUE(node) ? json_node_get_int(node) : 0;
}

static int show_status(void)
{
    g_autofree char *folder = cache_dir();
    g_autofree char *path = g_build_filename(folder, "components.json", NULL);
    g_autoptr(JsonParser) parser = json_parser_new();
    JsonNode *root = NULL;
    JsonObject *all;
    GList *ids;

    if (json_parser_load_from_file(parser, path, NULL))
        root = json_parser_get_root(parser);
    if (root == NULL || !JSON_NODE_HOLDS_OBJECT(root)) {
        puts("nema-autostart is not running (no status yet)");
        return 1;
    }
    all = json_node_get_object(root);
    ids = g_list_sort(json_object_get_members(all), by_string);
    for (GList *l = ids; l != NULL; l = l->next) {
        JsonNode *node = json_object_get_member(all, l->data);
        JsonObject *item;
        g_autofree char *proc = NULL, *extra = NULL;
        const char *state;
        gint64 pid, restarts;
        gboolean alive;

        if (!JSON_NODE_HOLDS_OBJECT(node))
            continue;
        item = json_node_get_object(node);
        pid = int_member(item, "pid");
        restarts = int_member(item, "restarts");
        proc = g_strdup_printf("/proc/%" G_GINT64_FORMAT, pid);
        alive = pid != 0 && g_file_test(proc, G_FILE_TEST_EXISTS);
        state = text_member(item, "state");
        if (strcmp(state, "running") == 0 && !alive)
            state = "stopped";
        extra = alive ? g_strdup_printf("pid %" G_GINT64_FORMAT, pid) : g_strdup(text_member(item, "reason"));
        printf("%-9s %-28s %s", state, (const char *)l->data, extra);
        if (restarts != 0)
            printf("  (restarted %" G_GINT64_FORMAT " times)", restarts);
        putchar('\n');
    }
    g_list_free(ids);
    return 0;
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "--supervise";

    if (strcmp(mode, "--provides") == 0 && argc == 3)
        return nema_provides(argv[2]) ? 0 : 1;
    if (strcmp(mode, "--list") == 0) {
        g_autoptr(GPtrArray) components = nema_components_collect();
        g_autoptr(GPtrArray) plan = nema_components_plan(components);

        for (guint i = 0; i < plan->len; i++) {
            const NemaStep *s = g_ptr_array_index(plan, i);

            printf("%-5s %-28s prio %-3d phase %d  %s\n", s->start ? "start" : "skip", s->comp->id, s->comp->priority,
                   s->comp->phase, s->start ? "" : s->reason);
        }
        return 0;
    }
    if (strcmp(mode, "--status") == 0)
        return show_status();
    if (strcmp(mode, "--supervise") == 0)
        return supervise();
    fputs(USAGE, stderr);
    return 2;
}
