/* nema-edge-snap: drag a window to the edge of the screen to snap it (like Windows).
 * The work is done by nema-snap. Only a real window move counts: resizing,
 * dragging text or files, panels and the desktop are ignored. */
#include "nema-common.h"
#include "nema-geometry.h"

#include <gtk/gtk.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MOVE_MIN 8 /* pixels the pointer must travel before the drag is examined */
#define TICK_MS 25

static const char USAGE[] =
    "nema-edge-snap: drag a window to the edge of the screen to snap it (like Windows).\n\n"
    "  left / right edge   the window fills that half of the screen\n"
    "  top edge            the window is maximized\n"
    "  a corner            the window fills that quarter\n\n"
    "While you drag, a translucent rectangle shows where the window will go (it needs the compositor,\n"
    "picom, which Nema starts; without one the snap still works, only the preview is missing).\n"
    "Release the mouse button and the window moves there; move the pointer back and it does not.\n\n"
    "It runs as a Nema component (X-Nema-Restart); switch it off with NEMA_DISABLE=edge-snap.\n";

typedef enum { IDLE, PRESSED, DRAGGING, IGNORED } Phase;

static struct {
    Phase phase;
    char *win;
    int start_x, start_y, ticks;
    NemaRect geo;
    gboolean have_geo;
    const char *action;
    GtkWidget *preview;
} state;

static gboolean debug_on;
static char *snap_tool;

static char *sh(const char *const *argv)
{
    char *out = NULL;

    if (nema_run(argv, 3, FALSE, &out, NULL) != 0)
        out[0] = '\0';
    return out;
}

#define SH(...) sh((const char *const[]){ __VA_ARGS__, NULL })

static gboolean window_geometry(const char *win, NemaRect *geo)
{
    static const char *const names[] = { "X", "Y", "WIDTH", "HEIGHT" };
    g_autofree char *out = SH("xdotool", "getwindowgeometry", "--shell", win);
    g_auto(GStrv) lines = g_strsplit(out, "\n", -1);
    int *fields[] = { &geo->x, &geo->y, &geo->w, &geo->h };
    unsigned found = 0;

    for (char **line = lines; *line != NULL; line++) {
        for (unsigned i = 0; i < 4; i++) {
            size_t n = strlen(names[i]);
            const char *v = *line + n + 1;

            if (strncmp(*line, names[i], n) == 0 && (*line)[n] == '=' &&
                (g_ascii_isdigit(v[0]) || (v[0] == '-' && g_ascii_isdigit(v[1])))) {
                *fields[i] = (int)CLAMP(g_ascii_strtoll(v, NULL, 10), -1000000, 1000000);
                found |= 1u << i;
            }
        }
    }
    return found == 0xF;
}

static gboolean is_normal_window(const char *win)
{
    static const char *const special[] = { "DESKTOP", "DOCK", "MENU", "POPUP", "TOOLTIP", "NOTIFICATION" };
    g_autofree char *kind = SH("xprop", "-id", win, "_NET_WM_WINDOW_TYPE");
    g_autofree char *wm_state = SH("xprop", "-id", win, "_NET_WM_STATE");

    for (gsize i = 0; i < G_N_ELEMENTS(special); i++)
        if (strstr(kind, special[i]) != NULL)
            return FALSE;
    return strstr(wm_state, "FULLSCREEN") == NULL;
}

static gboolean on_draw(GtkWidget *widget, cairo_t *cr, gpointer data)
{
    int w, h;
    const double r = 10, rad = G_PI / 180;

    (void)data;
    gtk_window_get_size(GTK_WINDOW(widget), &w, &h);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_new_sub_path(cr);
    cairo_arc(cr, w - r, r, r, -90 * rad, 0);
    cairo_arc(cr, w - r, h - r, r, 0, 90 * rad);
    cairo_arc(cr, r, h - r, r, 90 * rad, 180 * rad);
    cairo_arc(cr, r, r, r, 180 * rad, 270 * rad);
    cairo_close_path(cr);
    cairo_set_source_rgba(cr, 0.30, 0.55, 0.95, 0.28);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 0.45, 0.70, 1.0, 0.85);
    cairo_set_line_width(cr, 2);
    cairo_stroke(cr);
    return TRUE;
}

static GtkWidget *preview_new(GdkScreen *screen)
{
    GtkWidget *win = gtk_window_new(GTK_WINDOW_POPUP);
    GdkVisual *visual = gdk_screen_get_rgba_visual(screen);
    cairo_region_t *nothing = cairo_region_create();

    gtk_widget_set_app_paintable(win, TRUE);
    gtk_window_set_decorated(GTK_WINDOW(win), FALSE);
    gtk_window_set_skip_taskbar_hint(GTK_WINDOW(win), TRUE);
    gtk_window_set_keep_above(GTK_WINDOW(win), TRUE);
    if (visual != NULL)
        gtk_widget_set_visual(win, visual);
    g_signal_connect(win, "draw", G_CALLBACK(on_draw), NULL);
    gtk_widget_realize(win);
    gdk_window_input_shape_combine_region(gtk_widget_get_window(win), nothing, 0, 0); /* clicks go through */
    cairo_region_destroy(nothing);
    return win;
}

static void show_preview(GdkDisplay *display, GdkScreen *screen, int monitor)
{
    GdkMonitor *m = gdk_display_get_monitor(display, monitor);
    GdkRectangle wa;
    NemaRect area, rect;

    if (m == NULL)
        return;
    gdk_monitor_get_workarea(m, &wa);
    area = (NemaRect){ wa.x, wa.y, wa.width, wa.height };
    rect = area;
    (void)nema_snap_rect(state.action, area, &rect); /* "maximize" keeps the whole area */
    if (state.preview == NULL)
        state.preview = preview_new(screen);
    gtk_window_move(GTK_WINDOW(state.preview), rect.x, rect.y);
    gtk_window_resize(GTK_WINDOW(state.preview), MAX(1, rect.w), MAX(1, rect.h));
    gtk_widget_show(state.preview);
}

static void hide_preview(void)
{
    if (state.preview != NULL)
        gtk_widget_hide(state.preview);
}

static void reset(void)
{
    hide_preview();
    state.phase = IDLE;
    state.have_geo = FALSE;
    state.action = NULL;
    state.ticks = 0;
    g_clear_pointer(&state.win, g_free);
}

static void drag(GdkDisplay *display, GdkScreen *screen, int x, int y)
{
    int n = gdk_display_get_n_monitors(display), here = -1;
    g_autofree NemaRect *mons = g_new0(NemaRect, (gsize)MAX(n, 1));
    const char *action;

    for (int i = 0; i < n; i++) {
        GdkRectangle g;

        gdk_monitor_get_geometry(gdk_display_get_monitor(display, i), &g);
        mons[i] = (NemaRect){ g.x, g.y, g.width, g.height };
    }
    action = nema_zone_for(x, y, mons, (guint)MAX(n, 0), &here);
    if (g_strcmp0(action, state.action) == 0)
        return;
    if (debug_on)
        fprintf(stderr, "nema-edge-snap: zone %s (%d, %d)\n", action ? action : "None", x, y);
    state.action = action;
    if (action == NULL)
        hide_preview();
    else if (gdk_screen_is_composited(screen))
        show_preview(display, screen, here);
}

static gboolean tick(gpointer data)
{
    GdkDisplay *display = gdk_display_get_default();
    GdkScreen *screen = gdk_display_get_default_screen(display);
    GdkModifierType mask = 0;
    int x = 0, y = 0;

    (void)data;
    gdk_display_get_pointer(display, NULL, &x, &y, &mask); /* the one call that reads the button state */
    if (!(mask & GDK_BUTTON1_MASK)) {
        if (state.phase == DRAGGING && state.action != NULL && state.win != NULL && *state.win) {
            const char *command[] = { snap_tool, state.action, state.win, NULL };

            g_spawn_async(NULL, (char **)(uintptr_t)command, NULL,
                          G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                          NULL, NULL, NULL, NULL);
        }
        if (state.phase != IDLE)
            reset();
    } else if (state.phase == IDLE) {
        g_autofree char *out = SH("xdotool", "getactivewindow");

        state.win = g_strdup(g_strstrip(out));
        state.have_geo = state.win != NULL && *state.win != '\0' && window_geometry(state.win, &state.geo);
        state.start_x = x;
        state.start_y = y;
        state.phase = PRESSED;
    } else if (state.phase == PRESSED) {
        NemaRect now = { 0, 0, 0, 0 };
        gboolean have_now;

        if (abs(x - state.start_x) + abs(y - state.start_y) < MOVE_MIN)
            return G_SOURCE_CONTINUE;
        if (++state.ticks % 3 != 1) /* about every 75 ms: the window manager may be a moment late */
            return G_SOURCE_CONTINUE;
        have_now = state.win != NULL && *state.win != '\0' && window_geometry(state.win, &now);
        if (have_now && state.have_geo && (now.w != state.geo.w || now.h != state.geo.h))
            state.phase = IGNORED; /* a resize */
        else if (have_now && state.have_geo && (now.x != state.geo.x || now.y != state.geo.y))
            state.phase = is_normal_window(state.win) ? DRAGGING : IGNORED;
        else if (state.ticks > 40) /* text selection, a file drag, ... */
            state.phase = IGNORED;
    } else if (state.phase == DRAGGING) {
        drag(display, screen, x, y);
    }
    return G_SOURCE_CONTINUE;
}

int main(int argc, char **argv)
{
    const char *debug = g_getenv("NEMA_EDGE_DEBUG");

    if (argc > 1 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) {
        fputs(USAGE, stdout);
        return 0;
    }
    gtk_init(&argc, &argv);
    debug_on = debug != NULL && *debug != '\0';
    snap_tool = nema_sibling("nema-snap");
    g_timeout_add(TICK_MS, tick, NULL);
    gtk_main();
    return 0;
}
