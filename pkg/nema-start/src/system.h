/* IPC, power actions, log and texts. Free of GTK: this is the fast path. */
#pragma once
#include <glib.h>

typedef enum { IPC_OK, IPC_NONE, IPC_HUNG } IpcResult;

char *ipc_runtime_dir(void); /* NULL if the directory is unsafe */
char *ipc_path(const char *suffix);
gboolean ipc_is_command(const char *cmd);
IpcResult ipc_send(const char *cmd);
int ipc_acquire_lock(void); /* -1: another instance holds it */
void ipc_write_pid(void);
void ipc_remove_files(void);
void ipc_kill_hung(void);

void start_log(const char *format, ...) G_GNUC_PRINTF(1, 2);

typedef gboolean (*StartHas)(const char *program);
gboolean start_has_program(const char *program);
/* the installed commands of an action, best first: an array of argv (char **) */
GPtrArray *power_plan(const char *action, StartHas has);
gboolean power_needs_confirm(const char *action);
char *power_missing_message(const char *action);
char *power_explain(const char *errors);

gboolean start_is_arabic(void);
const char *start_tr(const char *key);
