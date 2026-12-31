/* When to lock and blank: the decisions of nema-idle. */
#ifndef NEMA_IDLE_LOGIC_H
#define NEMA_IDLE_LOGIC_H

#include <glib.h>

typedef struct {
    int lock_seconds, blank_seconds, battery_lock_seconds; /* 0 = never */
} NemaIdleConf;

/* Runs argv and returns what it printed (never NULL). Replaced in the tests. */
typedef char *(*NemaOutputFn)(const char *const *argv);

NemaIdleConf nema_idle_read_conf(const char *path);
/* A video is playing: do not lock now. */
gboolean nema_idle_inhibited(NemaOutputFn out);
gboolean nema_on_battery(const char *root);

#endif

/* TRUE when the computer slept since the last call. total: CLOCK_BOOTTIME minus CLOCK_MONOTONIC. */
gboolean nema_idle_resumed(double *slept, double total);
