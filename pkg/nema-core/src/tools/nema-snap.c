/* nema-snap: Windows-style window snapping for IceWM (keyboard driven).
 * Acts on the active window. Needs xdotool, xprop and icesh; xrandr is optional. */
#include "nema-common.h"
#include "nema-geometry.h"

#include <stdio.h>
#include <string.h>

static const char USAGE[] =
    "nema-snap: Windows-style window snapping for IceWM (keyboard driven).\n\n"
    "Usage: nema-snap ACTION [WINDOW_ID]\n"
    "  left right top bottom             halves of the screen\n"
    "  topleft topright bottomleft bottomright   quarters\n"
    "  center                            centered, 60% of the work area\n"
    "  maximize                          maximize (like Super+Up on Windows)\n"
    "  restore                           restore if maximized, otherwise minimize (Super+Down)\n"
    "  next-monitor prev-monitor         move to another monitor, same relative place\n"
    "Acts on the active window. Needs xdotool, xprop and icesh (ships with IceWM); xrandr is\n"
    "optional (multi-monitor). Default keys: Super+Left/Right/Up/Down, Super+Alt+Left/Right (top\n"
    "quarters), Super+Shift+Left/Right (bottom quarters), Super+Ctrl+Left/Right (other monitor).\n";

/* Standard output of a command, or "" when it fails. */
static char *sh(const char *const *argv)
{
    char *out = NULL;

    if (nema_run(argv, 10, FALSE, &out, NULL) != 0)
        out[0] = '\0';
    return out;
}

#define SH(...) sh((const char *const[]){ __VA_ARGS__, NULL })
#define DO(...) g_free(SH(__VA_ARGS__))

/* The first max integers in text; returns how many were found. */
static int ints(const char *text, int *values, int max)
{
    int n = 0;

    for (const char *p = text; *p != '\0' && n < max; p++) {
        char *end = NULL;

        if (g_ascii_isdigit(*p) || (*p == '-' && g_ascii_isdigit(p[1]))) {
            values[n++] = (int)CLAMP(g_ascii_strtoll(p, &end, 10), -1000000, 1000000);
            p = end - 1;
        }
    }
    return n;
}

static gboolean pair(const char *text, const char *pattern, int *a, int *b)
{
    g_autoptr(GRegex) regex = g_regex_new(pattern, 0, 0, NULL);
    g_autoptr(GMatchInfo) match = NULL;
    g_autofree char *one = NULL;
    g_autofree char *two = NULL;

    if (!g_regex_match(regex, text, 0, &match))
        return FALSE;
    one = g_match_info_fetch(match, 1);
    two = g_match_info_fetch(match, 2);
    *a = (int)CLAMP(g_ascii_strtoll(one, NULL, 10), -1000000, 1000000);
    *b = (int)CLAMP(g_ascii_strtoll(two, NULL, 10), -1000000, 1000000);
    return TRUE;
}

static int snap(const char *action, const char *win)
{
    g_autofree char *state = SH("xprop", "-id", win, "_NET_WM_STATE");
    g_autofree char *type = SH("xprop", "-id", win, "_NET_WM_WINDOW_TYPE");
    g_autofree char *extents = NULL, *geo = NULL, *area_text = NULL, *query = NULL;
    g_autoptr(GArray) mons = NULL;
    gboolean maximized;
    int ext[4] = { 0 }, wa[4] = { 0 }, l, r, t, b;
    NemaRect frame, workarea, target, *m;
    gboolean have_area;
    guint cur;
    char cw[16], ch[16], x[16], y[16];

    /* never touch the desktop, a panel or a fullscreen window */
    if (strstr(type, "DESKTOP") || strstr(type, "DOCK") || strstr(state, "FULLSCREEN"))
        return 0;
    maximized = strstr(state, "MAXIMIZED_HORZ") && strstr(state, "MAXIMIZED_VERT");
    if (strcmp(action, "maximize") == 0) {
        if (!maximized)
            DO("icesh", "-w", win, "maximize");
        return 0;
    }
    if (strcmp(action, "restore") == 0) {
        DO("icesh", "-w", win, maximized ? "restore" : "minimize");
        return 0;
    }

    extents = SH("xprop", "-id", win, "_NET_FRAME_EXTENTS");
    (void)ints(extents, ext, 4);
    l = ext[0];
    r = ext[1];
    t = ext[2];
    b = ext[3];
    geo = SH("xdotool", "getwindowgeometry", win);
    if (!pair(geo, "Position:\\s*(-?\\d+),(-?\\d+)", &frame.x, &frame.y) ||
        !pair(geo, "Geometry:\\s*(\\d+)x(\\d+)", &frame.w, &frame.h))
        return 1;
    frame.x -= l;
    frame.y -= t;
    frame.w += l + r;
    frame.h += t + b;

    area_text = SH("xprop", "-root", "_NET_WORKAREA");
    have_area = ints(area_text, wa, 4) == 4;
    workarea = (NemaRect){ wa[0], wa[1], wa[2], wa[3] };
    query = SH("xrandr", "--query");
    mons = nema_parse_monitors(query);
    if (mons->len == 0) {
        g_autofree char *size = SH("xdotool", "getdisplaygeometry");
        int dg[2];

        if (ints(size, dg, 2) == 2) {
            NemaRect whole = { 0, 0, dg[0], dg[1] };

            g_array_append_val(mons, whole);
        }
    }
    if (mons->len == 0)
        return 1;
    m = &g_array_index(mons, NemaRect, 0);
    cur = nema_pick_monitor(m, mons->len, frame);
    if (maximized)
        DO("icesh", "-w", win, "restore");

    if (strcmp(action, "next-monitor") == 0 || strcmp(action, "prev-monitor") == 0) {
        NemaRect from, to;
        guint other;
        double rx, ry, rw, rh;

        if (mons->len < 2)
            return 0;
        other = (cur + (action[0] == 'n' ? 1 : mons->len - 1)) % mons->len;
        from = have_area ? nema_intersect(m[cur], workarea) : m[cur];
        to = have_area ? nema_intersect(m[other], workarea) : m[other];
        rx = (double)(frame.x - from.x) / MAX(1, from.w);
        ry = (double)(frame.y - from.y) / MAX(1, from.h);
        rw = (double)frame.w / MAX(1, from.w);
        rh = (double)frame.h / MAX(1, from.h);
        target.x = to.x + (int)(rx * to.w);
        target.y = to.y + (int)(ry * to.h);
        target.w = MIN(to.w, (int)(rw * to.w));
        target.h = MIN(to.h, (int)(rh * to.h));
    } else if (!nema_snap_rect(action, have_area ? nema_intersect(m[cur], workarea) : m[cur], &target)) {
        return 2;
    }

    g_snprintf(cw, sizeof cw, "%d", MAX(50, target.w - l - r));
    g_snprintf(ch, sizeof ch, "%d", MAX(30, target.h - t - b));
    g_snprintf(x, sizeof x, "%d", target.x);
    g_snprintf(y, sizeof y, "%d", target.y);
    DO("xdotool", "windowsize", win, cw, ch, "windowmove", win, x, y);
    return 0;
}

int main(int argc, char **argv)
{
    g_autofree char *active = NULL;
    const char *win;

    if (argc < 2 || !g_strv_contains(nema_snap_actions, argv[1])) {
        puts(USAGE);
        return 2;
    }
    if (argc > 2) {
        win = argv[2];
    } else {
        active = SH("xdotool", "getactivewindow");
        win = g_strstrip(active);
    }
    return *win != '\0' ? snap(argv[1], win) : 1;
}
