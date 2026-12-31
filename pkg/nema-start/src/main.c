/* nema-start: the application menu of Nema Desktop. */
#include "core.h"
#include "system.h"
#include "ui.h"
#include <errno.h>
#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>

#define VERSION "0.0.1beta1"
static const char USAGE[] =
    "Usage: nema-start [option]\n\n"
    "  (no option)    open Nema Start, or close it if it is already open\n"
    "  --show         open it                --hide   close it\n"
    "  --daemon       keep it in memory, hidden, so that it opens instantly\n"
    "  --quit         stop a running instance\n"
    "  --reset-state  forget favorites and recent apps\n"
    "  --version      print the version\n";

static int run(const char *cmd, char *program)
{
    IpcResult result = ipc_send(cmd);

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
        if (ipc_send(cmd) == IPC_OK) return 0; /* another instance was just starting */
        if (g_get_monotonic_time() > deadline) {
            start_log("could not reach the instance that holds the lock");
            fputs("nema-start: another instance is not responding\n", stderr);
            return 1;
        }
        g_usleep(50000);
    }
    return start_ui_run(cmd, program); /* the lock is held until the process ends */
}

int main(int argc, char **argv)
{
    const char *cmd = argc > 1 ? argv[1] : "--toggle";

    g_setenv("NO_AT_BRIDGE", "1", FALSE); /* no accessibility bus: faster start */
    if (!strcmp(cmd, "-V") || !strcmp(cmd, "--version")) { puts("Nema Start " VERSION); return 0; }
    if (!strcmp(cmd, "-h") || !strcmp(cmd, "--help")) { fputs(USAGE, stdout); return 0; }
    if (argc == 2 && !strcmp(cmd, "--reset-state")) {
        g_autofree char *path = start_default_state_path();
        if (g_unlink(path) != 0 && errno != ENOENT) { perror("nema-start"); return 1; }
        puts("Favorites and recent apps were reset. Restart Nema Start to apply.");
        return 0;
    }
    if (!ipc_is_command(cmd) || argc > 2) { fputs(USAGE, stderr); return 2; }
    return run(cmd, argv[0]);
}
