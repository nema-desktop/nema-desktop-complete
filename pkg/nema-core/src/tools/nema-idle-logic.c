#include "nema-idle-logic.h"

#include <string.h>

static const char *const PLAYERS[] = { "mpv", "vlc", "celluloid", "totem", "smplayer", NULL };
static const char *const BROWSERS[] = { "firefox", "chromium", "google-chrome", "brave", NULL };

NemaIdleConf nema_idle_read_conf(const char *path)
{
    NemaIdleConf cfg = { 600, 900, 0 };
    const struct {
        const char *key;
        int *value;
    } keys[] = {
        { "lock_seconds", &cfg.lock_seconds },
        { "blank_seconds", &cfg.blank_seconds },
        { "battery_lock_seconds", &cfg.battery_lock_seconds },
    };
    g_autofree char *text = NULL;
    g_auto(GStrv) lines = NULL;

    if (!g_file_get_contents(path, &text, NULL, NULL))
        return cfg;
    lines = g_strsplit(text, "\n", -1);
    for (gsize i = 0; lines[i] != NULL; i++) {
        char *line = lines[i];
        char *eq, *value, *end = NULL;
        gint64 number;
        gsize n;

        line[strcspn(line, "#")] = '\0';
        eq = strchr(line, '=');
        if (eq == NULL)
            continue;
        *eq = '\0';
        value = g_strstrip(eq + 1);
        while (*value == '"' || *value == '\'')
            value++;
        for (n = strlen(value); n > 0 && (value[n - 1] == '"' || value[n - 1] == '\''); n--)
            value[n - 1] = '\0';
        value = g_strstrip(value);
        number = g_ascii_strtoll(value, &end, 10);
        if (end == value || *end != '\0')
            continue;
        for (gsize k = 0; k < G_N_ELEMENTS(keys); k++)
            if (strcmp(g_strstrip(line), keys[k].key) == 0)
                *keys[k].value = (int)CLAMP(number, 0, 86400 * 7);
    }
    return cfg;
}

static gboolean run_contains(NemaOutputFn out, const char *const *argv, const char *needle)
{
    g_autofree char *text = out(argv);

    return strstr(text, needle) != NULL;
}

/* A video player or browser is in front and sound is playing (also when not full screen). */
static gboolean playing_video(const char *window, NemaOutputFn out, gboolean browsers_count)
{
    const char *class_argv[] = { "xprop", "-id", window, "WM_CLASS", NULL };
    const char *sound[] = { "env", "LC_ALL=C", "pactl", "list", "sink-inputs", NULL };
    g_autofree char *raw = out(class_argv);
    g_autofree char *cls = g_ascii_strdown(raw, -1);
    gboolean known = FALSE;

    for (gsize i = 0; PLAYERS[i] != NULL; i++)
        known |= strstr(cls, PLAYERS[i]) != NULL;
    for (gsize i = 0; browsers_count && BROWSERS[i] != NULL; i++)
        known |= strstr(cls, BROWSERS[i]) != NULL;
    return known && run_contains(out, sound, "Corked: no");
}

gboolean nema_idle_inhibited(NemaOutputFn out)
{
    const char *ask[] = { "gdbus", "call", "--session", "--dest", "org.freedesktop.ScreenSaver", "--object-path",
                          "/org/freedesktop/ScreenSaver", "--method", "org.freedesktop.ScreenSaver.HasInhibit", NULL };
    const char *active[] = { "xprop", "-root", "_NET_ACTIVE_WINDOW", NULL };
    g_autofree char *reply = out(ask);
    g_autofree char *front = NULL;
    const char *window;

    if (g_str_has_prefix(reply, "(true"))
        return TRUE;
    front = out(active);
    g_strchomp(front);
    window = front + strlen(front);
    while (window > front && !g_ascii_isspace(window[-1]))
        window--;
    if (!g_str_has_prefix(window, "0x") || g_ascii_strtoull(window, NULL, 16) == 0)
        return FALSE;
    {
        const char *state[] = { "xprop", "-id", window, "_NET_WM_STATE", NULL };

        if (run_contains(out, state, "_NET_WM_STATE_FULLSCREEN"))
            return TRUE;
    }
    /* A browser asks the ScreenSaver service to wait while a video plays, not for music: when the
     * service is there, its sound alone says nothing. Players do not all ask, so sound counts. */
    return playing_video(window, out, strstr(reply, "false") == NULL);
}

gboolean nema_idle_resumed(double *slept, double total)
{
    /* the two clocks are not read at the same instant: ignore differences under a second */
    gboolean resumed = total - *slept > 1.0;

    *slept = total;
    return resumed;
}

gboolean nema_on_battery(const char *root)
{
    g_autoptr(GDir) dir = g_dir_open(root, 0, NULL);
    const char *name;

    while (dir != NULL && (name = g_dir_read_name(dir)) != NULL) {
        g_autofree char *path = NULL;
        g_autofree char *status = NULL;

        if (!g_str_has_prefix(name, "BAT"))
            continue;
        path = g_build_filename(root, name, "status", NULL);
        if (g_file_get_contents(path, &status, NULL, NULL) && strcmp(g_strstrip(status), "Discharging") == 0)
            return TRUE;
    }
    return FALSE;
}
