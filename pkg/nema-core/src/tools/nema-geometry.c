#include "nema-geometry.h"

#include <string.h>

#define EDGE 6    /* pixels from the screen edge that trigger a snap */
#define CORNER 90 /* pixels along an edge that count as its corner */

const char *const nema_snap_actions[] = {
    "left", "right", "top", "bottom", "topleft", "topright", "bottomleft", "bottomright",
    "center", "maximize", "restore", "next-monitor", "prev-monitor", NULL
};

gboolean nema_snap_rect(const char *action, NemaRect a, NemaRect *out)
{
    int hw = a.w / 2, hh = a.h / 2;
    const struct { const char *name; NemaRect r; } rects[] = {
        { "left", { a.x, a.y, hw, a.h } },
        { "right", { a.x + hw, a.y, a.w - hw, a.h } },
        { "top", { a.x, a.y, a.w, hh } },
        { "bottom", { a.x, a.y + hh, a.w, a.h - hh } },
        { "topleft", { a.x, a.y, hw, hh } },
        { "topright", { a.x + hw, a.y, a.w - hw, hh } },
        { "bottomleft", { a.x, a.y + hh, hw, a.h - hh } },
        { "bottomright", { a.x + hw, a.y + hh, a.w - hw, a.h - hh } },
        { "center", { a.x + a.w / 5, a.y + a.h / 5, a.w * 3 / 5, a.h * 3 / 5 } },
    };

    for (gsize i = 0; i < G_N_ELEMENTS(rects); i++) {
        if (strcmp(action, rects[i].name) == 0) {
            *out = rects[i].r;
            return TRUE;
        }
    }
    return FALSE;
}

NemaRect nema_intersect(NemaRect a, NemaRect b)
{
    int x0 = MAX(a.x, b.x), y0 = MAX(a.y, b.y);
    int x1 = MIN(a.x + a.w, b.x + b.w), y1 = MIN(a.y + a.h, b.y + b.h);

    return (NemaRect){ x0, y0, MAX(0, x1 - x0), MAX(0, y1 - y0) };
}

/* Screen numbers are small; clamp so that later sums cannot overflow. */
static int number(const GMatchInfo *match, int group)
{
    g_autofree char *s = g_match_info_fetch(match, group);

    return (int)CLAMP(g_ascii_strtoll(s, NULL, 10), -1000000, 1000000);
}

static int by_position(gconstpointer pa, gconstpointer pb)
{
    const NemaRect *a = pa, *b = pb;

    return a->x != b->x ? (a->x > b->x) - (a->x < b->x) : (a->y > b->y) - (a->y < b->y);
}

GArray *nema_parse_monitors(const char *text)
{
    GArray *list = g_array_new(FALSE, FALSE, sizeof(NemaRect));
    g_autoptr(GRegex) regex = g_regex_new(
        "^\\S+ connected (?:primary )?(\\d+)x(\\d+)\\+(-?\\d+)\\+(-?\\d+)", G_REGEX_MULTILINE, 0, NULL);
    g_autoptr(GMatchInfo) match = NULL;

    g_regex_match(regex, text, 0, &match);
    while (g_match_info_matches(match)) {
        NemaRect r = { number(match, 3), number(match, 4), number(match, 1), number(match, 2) };

        g_array_append_val(list, r);
        g_match_info_next(match, NULL);
    }
    g_array_sort(list, by_position); /* stable since GLib 2.32 */
    return list;
}

static gboolean contains(NemaRect m, int x, int y)
{
    return m.x <= x && x < m.x + m.w && m.y <= y && y < m.y + m.h;
}

guint nema_pick_monitor(const NemaRect *monitors, guint n, NemaRect frame)
{
    int cx = frame.x + frame.w / 2, cy = frame.y + frame.h / 2;

    for (guint i = 0; i < n; i++)
        if (contains(monitors[i], cx, cy))
            return i;
    return 0;
}

static gboolean inside(const NemaRect *monitors, guint n, int x, int y)
{
    for (guint i = 0; i < n; i++)
        if (contains(monitors[i], x, y))
            return TRUE;
    return FALSE;
}

/* Only the outer edges of the whole screen count: the line between two
 * monitors is somewhere a pointer simply passes through. */
const char *nema_zone_for(int x, int y, const NemaRect *monitors, guint n, int *here)
{
    const char *action = NULL;
    NemaRect m;
    gboolean left, right, top, bottom, near_l, near_r, near_t, near_b;

    *here = -1;
    for (guint i = 0; i < n && *here < 0; i++)
        if (contains(monitors[i], x, y))
            *here = (int)i;
    if (*here < 0)
        return NULL;
    m = monitors[*here];
    left = x < m.x + EDGE && !inside(monitors, n, m.x - 1, y);
    right = x >= m.x + m.w - EDGE && !inside(monitors, n, m.x + m.w, y);
    top = y < m.y + EDGE && !inside(monitors, n, x, m.y - 1);
    bottom = y >= m.y + m.h - EDGE && !inside(monitors, n, x, m.y + m.h);
    near_l = x < m.x + CORNER;
    near_r = x >= m.x + m.w - CORNER;
    near_t = y < m.y + CORNER;
    near_b = y >= m.y + m.h - CORNER;
    if (top)
        action = near_l ? "topleft" : near_r ? "topright" : "maximize";
    else if (bottom)
        action = near_l ? "bottomleft" : near_r ? "bottomright" : NULL;
    if (action == NULL && left)
        action = near_t ? "topleft" : near_b ? "bottomleft" : "left";
    else if (action == NULL && right)
        action = near_t ? "topright" : near_b ? "bottomright" : "right";
    return action;
}
