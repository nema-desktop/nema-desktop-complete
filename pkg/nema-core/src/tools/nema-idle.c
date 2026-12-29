/* nema-idle: lock the screen and blank the display after the user has been idle.
 *
 * ~/.config/nema/idle.conf (read again every cycle):
 *     lock_seconds=600     lock after this many idle seconds (0 = never)
 *     blank_seconds=900    turn the display off after this many idle seconds (0 = never)
 *     battery_lock_seconds=0   another lock time while on battery (0 = same)
 * Tests: NEMA_IDLE_LOCK_CMD, NEMA_IDLE_BLANK_CMD, NEMA_IDLE_INTERVAL, NEMA_CONF. */
#include "nema-common.h"
#include "nema-idle-logic.h"

#include <X11/Xlib.h>
#include <X11/extensions/scrnsaver.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static char *output(const char *const *argv)
{
    char *out = NULL;

    nema_run(argv, 3, FALSE, &out, NULL);
    return out;
}

static void run(const char *command)
{
    g_auto(GStrv) argv = NULL;
    g_autoptr(GError) error = NULL;

    if (!g_shell_parse_argv(command, NULL, &argv, &error) || !nema_spawn_detached((const char *const *)argv))
        fprintf(stderr, "nema-idle: cannot run '%s'\n", command);
}

/* The X server blanks the screen by itself after 10 minutes, even during a video.
 * Turn its timers off: idle.conf decides. DPMS stays enabled, so blanking still works. */
static void stop_x_timers(void)
{
    static const char *const commands[][6] = {
        { "xset", "s", "off", NULL }, { "xset", "s", "noblank", NULL }, { "xset", "dpms", "0", "0", "0", NULL },
    };

    for (gsize i = 0; i < G_N_ELEMENTS(commands); i++)
        nema_run(commands[i], 3, FALSE, NULL, NULL);
}

static const char *env_or(const char *name, const char *fallback)
{
    const char *value = g_getenv(name);

    return value != NULL ? value : fallback;
}

int main(int argc, char **argv)
{
    const char *lock_cmd = env_or("NEMA_IDLE_LOCK_CMD", "nema-power lock");
    const char *blank_cmd = env_or("NEMA_IDLE_BLANK_CMD", "xset dpms force off");
    double interval = g_ascii_strtod(env_or("NEMA_IDLE_INTERVAL", "5"), NULL);
    g_autofree char *dir = nema_conf_dir();
    g_autofree char *conf = g_build_filename(dir, "idle.conf", NULL);
    gboolean locked = FALSE, blanked = FALSE;
    double held = -DBL_MAX; /* last time something asked us to wait */
    Display *display;
    XScreenSaverInfo *info;

    if (argc > 1 && strcmp(argv[1], "--help") == 0) {
        puts("nema-idle: lock and blank after idle time, see ~/.config/nema/idle.conf");
        return 0;
    }
    if (!isfinite(interval) || interval < 0.05 || interval > 3600)
        interval = 5;
    display = XOpenDisplay(NULL);
    info = XScreenSaverAllocInfo();
    if (display == NULL || info == NULL) {
        fputs("nema-idle: cannot open the X display\n", stderr);
        return 1;
    }
    for (;;) {
        NemaIdleConf cfg;
        double idle, now;
        int first;

        stop_x_timers(); /* every time: other programs can turn them on again */
        cfg = nema_idle_read_conf(conf);
        if (cfg.battery_lock_seconds > 0 && nema_on_battery("/sys/class/power_supply"))
            cfg.lock_seconds = cfg.battery_lock_seconds;
        if (!XScreenSaverQueryInfo(display, DefaultRootWindow(display), info)) {
            fputs("nema-idle: the X server has no screen saver extension\n", stderr);
            return 1;
        }
        idle = (double)info->idle / 1000.0;
        first = cfg.lock_seconds;
        if (cfg.blank_seconds > 0 && (first == 0 || cfg.blank_seconds < first))
            first = cfg.blank_seconds;
        now = (double)g_get_monotonic_time() / G_USEC_PER_SEC;
        if (first > 0 && idle >= first - interval && !(locked || blanked) && nema_idle_inhibited(output))
            held = now;
        idle = MIN(idle, now - held); /* count again from the end of the video */
        if (idle < 1.0 && (locked || blanked))
            locked = blanked = FALSE; /* the user is back: arm again */
        if (cfg.lock_seconds > 0 && !locked && idle >= cfg.lock_seconds) {
            locked = TRUE;
            run(lock_cmd);
        }
        if (cfg.blank_seconds > 0 && !blanked && idle >= cfg.blank_seconds) {
            blanked = TRUE;
            run(blank_cmd);
        }
        g_usleep((gulong)(interval * G_USEC_PER_SEC));
    }
}
