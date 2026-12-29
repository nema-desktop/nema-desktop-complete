/* nema-osd: small on-screen indicator for volume and brightness.
 *
 * Usage: nema-osd volume PERCENT [muted]
 *        nema-osd brightness PERCENT
 * A rounded bar near the bottom of the screen for about a second; a new call replaces
 * the previous one. Exit status 1 without a display (callers then send a notification). */
#include "nema-common.h"
#include "nema-i18n.h"

#include <glib-unix.h>
#include <glib/gstdio.h>
#include <gtk/gtk.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define W 280
#define H 64

typedef struct {
    const char *bg, *panel, *fg, *accent, *danger, *border;
} Palette;

static const Palette DARK = { "#233448", "#2c4a66", "#F4F7FA", "#58C2B2", "#E5484D", "#3d5a78" };
static const Palette LIGHT = { "#F4F7FA", "#FFFFFF", "#1B2A3A", "#1F8F80", "#C62F36", "#C9D6E2" };

typedef struct {
    const Palette *p;
    gboolean volume, muted;
    int percent;
    char *text;
} Osd;

static void color(cairo_t *cr, const char *hex)
{
    GdkRGBA c = { 0 };

    gdk_rgba_parse(&c, hex);
    cairo_set_source_rgb(cr, c.red, c.green, c.blue);
}

static void line(cairo_t *cr, double x0, double y0, double x1, double y1)
{
    cairo_move_to(cr, x0, y0);
    cairo_line_to(cr, x1, y1);
}

static gboolean draw(GtkWidget *widget, cairo_t *cr, gpointer data)
{
    const Osd *o = data;
    const char *value = o->muted ? o->p->danger : o->p->accent;
    const double r = 14, cx = 34, cy = H / 2.0, x0 = 62, x1 = W - 58;
    cairo_text_extents_t extents;

    (void)widget;
    color(cr, o->p->bg);
    cairo_new_path(cr);
    cairo_arc(cr, W - r, r, r, -G_PI / 2, 0);
    cairo_arc(cr, W - r, H - r, r, 0, G_PI / 2);
    cairo_arc(cr, r, H - r, r, G_PI / 2, G_PI);
    cairo_arc(cr, r, r, r, G_PI, 1.5 * G_PI);
    cairo_close_path(cr);
    cairo_fill_preserve(cr);
    color(cr, o->p->border);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);

    color(cr, o->p->fg);
    cairo_set_line_width(cr, 2.4);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_new_path(cr);
    if (o->volume) { /* speaker */
        cairo_move_to(cr, cx - 12, cy - 5);
        cairo_line_to(cr, cx - 6, cy - 5);
        cairo_line_to(cr, cx + 1, cy - 11);
        cairo_line_to(cr, cx + 1, cy + 11);
        cairo_line_to(cr, cx - 6, cy + 5);
        cairo_line_to(cr, cx - 12, cy + 5);
        cairo_close_path(cr);
        cairo_fill(cr);
        if (o->muted) {
            color(cr, value);
            line(cr, cx + 6, cy - 6, cx + 16, cy + 6);
            line(cr, cx + 16, cy - 6, cx + 6, cy + 6);
            cairo_stroke(cr);
        } else {
            for (int i = 0; i < 2; i++) {
                if (o->percent <= 33 * i)
                    continue;
                cairo_new_path(cr);
                cairo_arc(cr, cx + 1, cy, i == 0 ? 7 : 12, -0.9, 0.9);
                cairo_stroke(cr);
            }
        }
    } else { /* sun */
        cairo_arc(cr, cx, cy, 6, 0, 2 * G_PI);
        cairo_fill(cr);
        for (int i = 0; i < 8; i++) {
            double a = i * G_PI / 4;

            line(cr, cx + 10 * cos(a), cy + 10 * sin(a), cx + 14 * cos(a), cy + 14 * sin(a));
        }
        cairo_stroke(cr);
    }

    cairo_set_line_width(cr, 8);
    color(cr, o->p->panel);
    line(cr, x0, cy, x1, cy);
    cairo_stroke(cr);
    if (o->percent > 0 && !o->muted) {
        color(cr, value);
        line(cr, x0, cy, x0 + (x1 - x0) * o->percent / 100.0, cy);
        cairo_stroke(cr);
    }
    color(cr, o->p->fg);
    cairo_select_font_face(cr, "sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 15);
    cairo_text_extents(cr, o->text, &extents);
    cairo_move_to(cr, W - 12 - extents.width, cy + extents.height / 2);
    cairo_show_text(cr, o->text);
    return FALSE;
}

static const Palette *palette(void)
{
    g_autofree char *dir = nema_conf_dir();
    g_autofree char *path = g_build_filename(dir, "theme-mode", NULL);
    g_autofree char *mode = NULL;

    if (g_file_get_contents(path, &mode, NULL, NULL) && strcmp(g_strstrip(mode), "light") == 0)
        return &LIGHT;
    return &DARK;
}

static char *pid_file(void)
{
    const char *runtime = g_getenv("XDG_RUNTIME_DIR");

    return g_build_filename(runtime != NULL && *runtime != '\0' ? runtime : "/tmp", "nema-osd.pid", NULL);
}

/* ends the indicator that is still on screen; the number is checked, it may have been reused */
static void replace_previous(const char *path)
{
    g_autofree char *old = NULL;
    g_autofree char *mine = g_strdup_printf("%ld", (long)getpid());

    if (g_file_get_contents(path, &old, NULL, NULL)) {
        gint64 pid = g_ascii_strtoll(old, NULL, 10);

        if (pid > 1 && pid <= G_MAXINT && pid != getpid()) {
            g_autofree char *comm_path = g_strdup_printf("/proc/%" G_GINT64_FORMAT "/comm", pid);
            g_autofree char *comm = NULL;

            if (g_file_get_contents(comm_path, &comm, NULL, NULL) && g_str_has_prefix(comm, "nema-osd"))
                kill((pid_t)pid, SIGTERM);
        }
    }
    g_file_set_contents(path, mine, -1, NULL);
}

static gboolean quit(gpointer data)
{
    (void)data;
    gtk_main_quit();
    return G_SOURCE_REMOVE;
}

int main(int argc, char **argv)
{
    Osd osd = { 0 };
    g_autofree char *path = NULL;
    g_autofree char *lang = NULL;
    const char *ms = g_getenv("NEMA_OSD_MS");
    guint timeout = 1300;
    char *end = NULL;
    double number;
    GtkWidget *window, *area;
    GdkDisplay *display;
    GdkMonitor *monitor;
    GdkRectangle g;
    int x = 0, y = 0;

    if (argc < 3 || (strcmp(argv[1], "volume") != 0 && strcmp(argv[1], "brightness") != 0)) {
        fputs("Usage: nema-osd volume PERCENT [muted]\n       nema-osd brightness PERCENT\n", stderr);
        return 2;
    }
    number = g_ascii_strtod(argv[2], &end);
    if (end == argv[2] || *end != '\0' || !isfinite(number))
        return 2;
    osd.volume = strcmp(argv[1], "volume") == 0;
    osd.percent = (int)CLAMP(number, 0, 100);
    for (int i = 3; i < argc; i++)
        osd.muted |= strcmp(argv[i], "muted") == 0;
    if (!gtk_init_check(NULL, NULL))
        return 1;
    if (ms != NULL && *ms != '\0')
        timeout = (guint)CLAMP(g_ascii_strtoll(ms, NULL, 10), 0, 60000);

    path = pid_file();
    replace_previous(path);
    osd.p = palette();
    lang = nema_language();
    osd.text = osd.muted ? nema_translate("Muted", lang, NULL) : g_strdup_printf("%d%%", osd.percent);

    window = gtk_window_new(GTK_WINDOW_POPUP);
    gtk_widget_set_app_paintable(window, TRUE);
    gtk_window_set_decorated(GTK_WINDOW(window), FALSE);
    gtk_window_set_skip_taskbar_hint(GTK_WINDOW(window), TRUE);
    gtk_window_set_keep_above(GTK_WINDOW(window), TRUE);
    gtk_window_set_accept_focus(GTK_WINDOW(window), FALSE);
    gtk_window_set_default_size(GTK_WINDOW(window), W, H);
    gtk_window_set_title(GTK_WINDOW(window), "nema-osd");
    if (gdk_screen_get_rgba_visual(gtk_widget_get_screen(window)) != NULL)
        gtk_widget_set_visual(window, gdk_screen_get_rgba_visual(gtk_widget_get_screen(window)));
    area = gtk_drawing_area_new();
    g_signal_connect(area, "draw", G_CALLBACK(draw), &osd);
    gtk_container_add(GTK_CONTAINER(window), area);

    display = gdk_display_get_default();
    gdk_device_get_position(gdk_seat_get_pointer(gdk_display_get_default_seat(display)), NULL, &x, &y);
    monitor = gdk_display_get_monitor_at_point(display, x, y);
    if (monitor == NULL)
        monitor = gdk_display_get_primary_monitor(display);
    gdk_monitor_get_workarea(monitor, &g);
    gtk_window_move(GTK_WINDOW(window), g.x + (g.width - W) / 2, g.y + g.height - H - 90);
    gtk_widget_show_all(window);
    g_timeout_add(timeout, quit, NULL);
    g_unix_signal_add(SIGTERM, quit, NULL);
    gtk_main();

    g_remove(path);
    g_free(osd.text);
    return 0;
}
