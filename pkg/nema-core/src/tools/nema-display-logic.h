/* Screen layouts: parsing xrandr and deciding what is safe to restore. */
#ifndef NEMA_DISPLAY_LOGIC_H
#define NEMA_DISPLAY_LOGIC_H

#include "nema-json.h"

typedef struct {
    char *name;
    gboolean primary, active;
    char *pos, *rotate, *mode, *rate; /* pos, mode and rate may be NULL */
    GPtrArray *modes;
} NemaOutput;

/* Connected outputs of `xrandr --query`; empty when a lit screen cannot be read. */
GPtrArray *nema_parse_outputs(const char *text);
/* "eDP-1+HDMI-1" style key, names sorted. */
char *nema_outputs_key(GPtrArray *outputs);
/* The layout as `save` writes it. */
JsonObject *nema_layout(GPtrArray *outputs);
/* The xrandr arguments for a saved layout, or an empty array when it would not
 * be safe. */
GPtrArray *nema_restore_args(GPtrArray *outputs, JsonObject *saved);

#endif
