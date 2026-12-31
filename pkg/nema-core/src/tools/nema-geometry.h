/* Window snapping geometry, shared by nema-snap and nema-edge-snap. */
#ifndef NEMA_GEOMETRY_H
#define NEMA_GEOMETRY_H

#include <glib.h>

typedef struct {
    int x, y, w, h;
} NemaRect;

extern const char *const nema_snap_actions[]; /* NULL terminated */

/* Frame rectangle inside area for a placing action; FALSE for other actions. */
gboolean nema_snap_rect(const char *action, NemaRect area, NemaRect *out);
NemaRect nema_intersect(NemaRect a, NemaRect b);
/* Connected monitors of `xrandr --query`, sorted by x then y (array of NemaRect). */
GArray *nema_parse_monitors(const char *text);
guint nema_pick_monitor(const NemaRect *monitors, guint n, NemaRect frame);
/* The snap action for a pointer position, or NULL. *here receives the index of
 * the monitor under the pointer, or -1. */
const char *nema_zone_for(int x, int y, const NemaRect *monitors, guint n, int *here);

#endif
