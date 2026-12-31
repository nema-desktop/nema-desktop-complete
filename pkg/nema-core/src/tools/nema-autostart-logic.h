/* The component manager of the Nema session: what starts, and keeping it running. */
#ifndef NEMA_AUTOSTART_LOGIC_H
#define NEMA_AUTOSTART_LOGIC_H

#include <glib.h>
#include <sys/types.h>

#define NEMA_RESTART_LIMIT 5       /* restarts ... */
#define NEMA_RESTART_WINDOW 60.0   /* ... within this many seconds, then give up */

typedef struct {
    char *id, *path;
    GHashTable *entry; /* keys of [Desktop Entry] */
    char **argv;       /* never NULL, may be empty */
    char **provides;   /* never NULL, may be empty */
    int priority, phase, delay;
    gboolean restart;
} NemaComponent;

typedef struct {
    NemaComponent *comp; /* owned */
    gboolean start;
    char *reason;        /* "ok" when it starts */
} NemaStep;

/* All component files of this session (of NemaComponent). Reads the environment. */
GPtrArray *nema_components_collect(void);
/* Decide what starts, in start order. Takes over the components. */
GPtrArray *nema_components_plan(GPtrArray *components);
gboolean nema_provides(const char *capability);

typedef struct {
    NemaComponent *comp;
    pid_t pid;              /* 0: not running */
    double starts[NEMA_RESTART_LIMIT + 1];
    int n_starts;
    const char *state;
    char *reason;
    gboolean gave_up;
} NemaItem;

/* The outside world, replaced in the tests. */
typedef struct {
    pid_t (*spawn)(const NemaComponent *comp, void *data, GError **error);
    /* TRUE when the process has ended; code is its exit status, or minus the signal */
    gboolean (*poll)(pid_t pid, void *data, int *code);
    double (*clock)(void *data);
    void (*log)(const char *text, void *data);
    void *data;
} NemaHost;

typedef struct {
    NemaHost host;
    GPtrArray *items; /* of NemaItem */
} NemaRunner;

NemaRunner *nema_runner_new(const NemaHost *host);
void nema_runner_add(NemaRunner *runner, const NemaStep *step);
void nema_runner_tick(NemaRunner *runner);
void nema_runner_free(NemaRunner *runner);
/* The state of everything as JSON text. */
char *nema_runner_status(const NemaRunner *runner);

#endif
