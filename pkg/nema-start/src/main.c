/* Command line entry point: the fast path never initialises GTK. */
#include "app.h"
#include "core.h"
#include "sys.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static const char *const USAGE =
    "Usage: nema-start [option]\n\n"
    "  (no option)    open Nema Start, or close it if it is already open\n"
    "  --show         open it                --hide   close it\n"
    "  --daemon       keep it in memory, hidden, so that it opens instantly\n"
    "  --quit         stop a running instance\n"
    "  --reset-state  forget favorites and recent apps\n"
    "  --version      print the version\n";

static int run(const char *cmd)
{
    IpcResult result = ipc_send(cmd, 1000);

    if (result == IPC_OK) return 0;
    if (result == IPC_HUNG) {
        start_log("the running instance does not answer; replacing it");
        ipc_kill_hung();
        g_usleep(100000);
    }
    if (!strcmp(cmd, "--hide") || !strcmp(cmd, "--quit")) return 0; /* nothing is running */

    gint64 deadline = g_get_monotonic_time() + 3 * G_USEC_PER_SEC;
    int lock;
    while ((lock = ipc_acquire_lock()) < 0) {
        if (ipc_send(cmd, 1000) == IPC_OK) return 0; /* another instance was just starting */
        if (g_get_monotonic_time() > deadline) {
            start_log("could not reach the instance that holds the lock");
            fputs("nema-start: another instance is not responding\n", stderr);
            return 1;
        }
        g_usleep(50000);
    }
    return nema_start_ui_run(cmd, lock); /* the lock is held until the process ends */
}

int main(int argc, char **argv)
{
    static const char *const COMMANDS[] = { "--toggle", "--show", "--hide", "--daemon", "--quit", NULL };
    const char *first = argc > 1 ? argv[1] : NULL;

    g_setenv("NO_AT_BRIDGE", "1", FALSE); /* no accessibility bus: faster start */
    if (first && (!strcmp(first, "-V") || !strcmp(first, "--version"))) {
        puts("Nema Start " NEMA_START_VERSION);
        return 0;
    }
    if (first && (!strcmp(first, "-h") || !strcmp(first, "--help"))) {
        puts(USAGE);
        return 0;
    }
    if (argc == 2 && !strcmp(first, "--reset-state")) {
        g_autofree char *path = start_default_state_path();
        if (unlink(path) != 0 && errno != ENOENT) {
            fprintf(stderr, "nema-start: %s\n", g_strerror(errno));
            return 1;
        }
        puts("Favorites and recent apps were reset. Restart Nema Start to apply.");
        return 0;
    }
    const char *cmd = first ? first : "--toggle";
    if (argc > 2 || !g_strv_contains(COMMANDS, cmd)) {
        fputs(USAGE, stderr);
        return 2;
    }
    return run(cmd);
}
