/* The control socket, lock and pid files, and the power actions (no display needed). */
#define _GNU_SOURCE
#include "sys.h"
#include <glib/gstdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static char *runtime;

static pid_t serve(int delay_ms)
{
    int server = ipc_listen();
    g_assert_cmpint(server, >=, 0);
    pid_t pid = fork();
    if (pid == 0) {
        GPollFD p = { server, G_IO_IN, 0 };
        g_poll(&p, 1, 3000);
        int c = accept(server, NULL, NULL);
        char buf[64];
        ssize_t n = recv(c, buf, sizeof buf, 0);
        g_usleep(delay_ms * 1000);
        if (n == 7 && !memcmp(buf, "--show\n", 7)) send(c, "ok\n", 3, MSG_NOSIGNAL);
        _exit(0);
    }
    close(server);
    return pid;
}

static void socket_test(void)
{
    g_assert_cmpint(ipc_send("--toggle", 200), ==, IPC_NONE);
    close(ipc_listen()); /* the file stays, nobody listens */
    g_assert_cmpint(ipc_send("--toggle", 200), ==, IPC_NONE);
    pid_t p = serve(0);
    g_assert_cmpint(ipc_send("--show", 1000), ==, IPC_OK);
    waitpid(p, NULL, 0);
    p = serve(600);
    g_assert_cmpint(ipc_send("--show", 200), ==, IPC_HUNG);
    waitpid(p, NULL, 0);
}

static void lock_test(void)
{
    int first = ipc_acquire_lock();
    g_assert_cmpint(first, >=, 0);
    g_assert_cmpint(ipc_acquire_lock(), <, 0);
    close(first);
    pid_t p = fork();
    if (p == 0) _exit(ipc_acquire_lock() >= 0 ? 0 : 1);
    int status;
    waitpid(p, &status, 0);
    g_assert_cmpint(status, ==, 0);
    int again = ipc_acquire_lock(); /* released when the process died */
    g_assert_cmpint(again, >=, 0);
    close(again);
}

static void pid_test(void)
{
    ipc_write_pid(); /* this test process is not "nema-start" */
    g_assert_false(ipc_kill_hung());
    g_autofree char *path = ipc_path("pid");
    g_assert_true(g_file_set_contents(path, "not a number", -1, NULL));
    g_assert_false(ipc_kill_hung());
}

static void fallback_dir(void)
{
    g_unsetenv("XDG_RUNTIME_DIR");
    g_autofree char *path = ipc_runtime_dir();
    struct stat st;
    g_assert_cmpint(stat(path, &st), ==, 0);
    g_assert_cmpint(st.st_mode & 0777, ==, 0700);
    g_setenv("XDG_RUNTIME_DIR", runtime, TRUE);
    g_rmdir(path);
}

static gboolean has(GPtrArray *a, const char *joined)
{
    for (guint i = 0; i < a->len; i++) {
        g_autofree char *s = g_strjoinv(" ", a->pdata[i]);
        if (!strcmp(s, joined)) return TRUE;
    }
    return FALSE;
}

static void plan(void)
{
    static const char *const ACTIONS[] = { "lock", "suspend", "logout", "reboot", "poweroff" };
    for (int i = 0; i < 5; i++) {
        g_autoptr(GPtrArray) c = power_candidates(ACTIONS[i]);
        g_assert_cmpuint(c->len, >, 0);
        g_assert_cmpint(power_needs_confirm(ACTIONS[i]), ==, i >= 2);
        for (guint k = 0; i >= 2 && k < c->len; k++) {
            char **cmd = c->pdata[k];
            if (!strcmp(cmd[0], "nema-power")) g_assert_true(g_strv_contains((const char *const *)cmd, "--yes"));
        }
    }
    g_setenv("XDG_SESSION_ID", "7", TRUE);
    g_autoptr(GPtrArray) out = power_candidates("logout");
    g_assert_cmpstr(((char **)out->pdata[0])[0], ==, "nema-session");
    g_assert_true(has(out, "loginctl terminate-session 7"));
    g_assert_cmpstr(((char **)out->pdata[out->len - 1])[0], ==, "pkill");
    g_unsetenv("XDG_SESSION_ID");
    g_autoptr(GPtrArray) none = power_candidates("logout");
    g_assert_cmpuint(none->len, ==, out->len - 1);

    g_autofree char *old = g_strdup(g_getenv("PATH"));
    g_autofree char *dir = g_dir_make_tmp("plan-XXXXXX", NULL);
    g_autofree char *tool = g_build_filename(dir, "loginctl", NULL);
    g_assert_true(g_file_set_contents(tool, "#!/bin/sh\n", -1, NULL));
    g_chmod(tool, 0755);
    g_setenv("PATH", dir, TRUE);
    g_autoptr(GPtrArray) only = power_plan("reboot");
    g_assert_cmpuint(only->len, ==, 1);
    g_assert_true(has(only, "loginctl reboot"));
    g_unlink(tool);
    g_autoptr(GPtrArray) empty = power_plan("lock");
    g_assert_cmpuint(empty->len, ==, 0);
    g_assert_nonnull(strstr(power_missing_message("lock"), "screen locker"));
    g_setenv("PATH", old, TRUE);
    g_rmdir(dir);
}

static char *explain(const char *action, const char *error)
{
    g_autoptr(GPtrArray) e = g_ptr_array_new();
    if (error) g_ptr_array_add(e, (gpointer)error);
    return power_explain(action, e);
}

static void explain_test(void)
{
    g_autofree char *a = explain("reboot", "Failed to reboot system via logind: Interactive authentication required.");
    g_assert_nonnull(strstr(a, "polkit-gnome"));
    g_assert_nonnull(strstr(a, "Interactive authentication required"));
    g_autofree char *b = explain("lock", "bash: i3lock: No such file or directory");
    g_assert_nonnull(strstr(b, "missing"));
    g_autofree char *c = explain("lock", "boom");
    g_assert_nonnull(strstr(c, "failed"));
    g_autofree char *d = explain("lock", NULL);
    g_assert_cmpstr(d, ==, "The command failed.");
}

typedef struct { GMainLoop *loop; char *failed; } Run;
static void on_fail(const char *action, const char *message, gpointer d) { (void)action; ((Run *)d)->failed = g_strdup(message); }
static void on_done(gpointer d) { g_main_loop_quit(((Run *)d)->loop); }
static gboolean give_up(gpointer d) { (void)d; g_assert_not_reached(); return FALSE; }

static char *run_job(const char *first, const char *second, int grace)
{
    Run r = { g_main_loop_new(NULL, FALSE), NULL };
    GPtrArray *commands = g_ptr_array_new_with_free_func((GDestroyNotify)g_strfreev);
    const char *scripts[] = { first, second };
    for (int i = 0; i < 2 && scripts[i]; i++) {
        char **cmd = g_new0(char *, 4);
        if (*scripts[i] == '/') cmd[0] = g_strdup(scripts[i]);
        else { cmd[0] = g_strdup("sh"); cmd[1] = g_strdup("-c"); cmd[2] = g_strdup(scripts[i]); }
        g_ptr_array_add(commands, cmd);
    }
    guint timer = g_timeout_add(8000, give_up, NULL);
    power_job_start("reboot", commands, grace, on_fail, on_done, &r);
    g_main_loop_run(r.loop);
    g_source_remove(timer);
    g_main_loop_unref(r.loop);
    return r.failed;
}

static void job(void)
{
    const char *bad = "echo 'Interactive authentication required.' >&2; exit 1";
    g_assert_null(run_job("exit 0", "/nonexistent/never", 400));
    g_assert_null(run_job(bad, "exit 0", 400));
    g_autofree char *failed = run_job(bad, "/nonexistent/prog", 400);
    g_assert_nonnull(failed);
    g_assert_nonnull(strstr(failed, "polkit-gnome"));
    g_assert_null(run_job("sleep 1", NULL, 300)); /* still running counts as success */
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    runtime = g_dir_make_tmp("sys-XXXXXX", NULL);
    g_setenv("XDG_RUNTIME_DIR", runtime, TRUE);
    g_setenv("XDG_CACHE_HOME", runtime, TRUE);
    g_test_add_func("/socket", socket_test);
    g_test_add_func("/lock", lock_test);
    g_test_add_func("/pid", pid_test);
    g_test_add_func("/fallback-dir", fallback_dir);
    g_test_add_func("/plan", plan);
    g_test_add_func("/explain", explain_test);
    g_test_add_func("/job", job);
    return g_test_run();
}
