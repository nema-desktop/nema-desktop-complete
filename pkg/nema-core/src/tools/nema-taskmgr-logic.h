/* What the task manager reads from /proc. */
#ifndef NEMA_TASKMGR_LOGIC_H
#define NEMA_TASKMGR_LOGIC_H

#include <glib.h>
#include <sys/types.h>

typedef struct {
    int pid;
    uid_t uid;
    char *name, *user;
    guint64 ticks;
    gint64 rss; /* bytes */
} NemaProcess;

NemaProcess *nema_process_read(const char *proc, int pid); /* NULL when it vanished */
void nema_process_free(gpointer process);
GHashTable *nema_processes_read(const char *proc);         /* pid -> NemaProcess */
double nema_cpu_percent(const NemaProcess *before, const NemaProcess *now, double seconds);
void nema_cpu_times(const char *proc, guint64 *busy, guint64 *total);
void nema_memory(const char *proc, gint64 *used, gint64 *total);
char *nema_human(gint64 bytes);
/* Ends a process. Refuses PID 1, the caller itself and anything that is not one process. */
gboolean nema_terminate(int pid, gboolean force, GError **error);

#endif
