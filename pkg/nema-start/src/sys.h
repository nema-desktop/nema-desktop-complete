/* Log, control socket, lock and pid files, power actions. GLib only: no GTK, so it can be tested anywhere. */
#pragma once
#include <glib.h>

void start_log(const char *format, ...) G_GNUC_PRINTF(1, 2);

/* ---- talking to a running instance ---- */
typedef enum { IPC_OK, IPC_NONE, IPC_HUNG } IpcResult;
char *ipc_runtime_dir(void);          /* NULL if the fallback directory is unsafe */
char *ipc_path(const char *suffix);   /* "sock", "lock", "pid"; NULL as above */
IpcResult ipc_send(const char *cmd, int timeout_ms);
int ipc_acquire_lock(void);           /* file descriptor, or -1 */
int ipc_listen(void);                 /* non-blocking listening socket, or -1 */
void ipc_write_pid(void);
void ipc_remove_runtime_files(void);
gboolean ipc_kill_hung(void);

/* ---- power actions ---- */
#define POWER_GRACE_MS 2000
GPtrArray *power_candidates(const char *action);   /* char ** each, best first */
GPtrArray *power_plan(const char *action);         /* only the installed programs */
gboolean power_needs_confirm(const char *action);
const char *power_missing_message(const char *action);
char *power_explain(const char *action, const GPtrArray *errors);

/* Runs the commands in turn until one succeeds. on_fail is called if none does,
 * then on_done in every case. Takes ownership of commands. */
void power_job_start(const char *action, GPtrArray *commands, int grace_ms,
                     void (*on_fail)(const char *action, const char *message, gpointer data),
                     void (*on_done)(gpointer data), gpointer data);
