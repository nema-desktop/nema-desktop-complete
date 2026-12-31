/* nema-power-dialog: the Nema power menu (lock, log out, suspend, restart, shut down).
 *
 * Prints the chosen action (lock|logout|suspend|reboot|poweroff) on stdout and exits 0;
 * exits 1 when cancelled. nema-power runs the action. Keys: L O S R P, Esc cancels.
 * Test hook: NEMA_DIALOG_AUTO="poweroff" picks and confirms that action without a mouse. */
#include "nema-common.h"
#include "nema-i18n.h"
#include "nema-palette.h"

#include <gtk/gtk.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    const char *id, *label;
    char key;
    const char *ask; /* NULL: no confirmation */
} Action;

static const Action ACTIONS[] = {
    { "lock", "Lock", 'l', NULL },
    { "logout", "Log out", 'o', "Log out of Nema Desktop?" },
    { "suspend", "Suspend", 's', NULL },
    { "reboot", "Restart", 'r', "Restart the computer now?" },
    { "poweroff", "Shut down", 'p', "Shut down the computer now?" },
};

static const NemaPalette *P;
static char *language;
static GtkWidget *window, *stack, *menu_page, *confirm_page, *first_button;
static const Action *pending;
static gboolean confirming;
static const char *result;

static char *tr(const char *text)
{
    return nema_translate(text, language, NULL);
}

static void color(cairo_t *cr, const char *hex)
{
    GdkRGBA c = { 0 };

    gdk_rgba_parse(&c, hex);
    cairo_set_source_rgb(cr, c.red, c.green, c.blue);
}

static gboolean draw_icon(GtkWidget *widget, cairo_t *cr, gpointer data)
{
    const char *kind = ((const Action *)data)->id;
    const double cx = 32, cy = 28, r = 22;

    (void)widget;
    color(cr, P->accent);
    cairo_set_line_width(cr, MAX(2.0, r / 7));
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_new_path(cr);
    if (strcmp(kind, "lock") == 0) {
        double w = r * 1.3, h = r * 0.95;

        cairo_rectangle(cr, cx - w / 2, cy - h / 6, w, h);
        cairo_fill(cr);
        cairo_new_path(cr);
        cairo_arc(cr, cx, cy - h / 6, w * 0.32, G_PI, 2 * G_PI);
        cairo_line_to(cr, cx + w * 0.32, cy - h / 6 + 1);
        cairo_move_to(cr, cx - w * 0.32, cy - h / 6);
        cairo_line_to(cr, cx - w * 0.32, cy - h / 6 + 1);
        cairo_stroke(cr);
    } else if (strcmp(kind, "logout") == 0) {
        double x0 = cx - r * 0.75, y0 = cy - r * 0.8, x1 = cx + r * 0.05, y1 = cy + r * 0.8;

        cairo_move_to(cr, x1, y0);
        cairo_line_to(cr, x0, y0);
        cairo_line_to(cr, x0, y1);
        cairo_line_to(cr, x1, y1);
        cairo_stroke(cr);
        cairo_move_to(cr, cx - r * 0.25, cy);
        cairo_line_to(cr, cx + r * 0.85, cy);
        cairo_move_to(cr, cx + r * 0.5, cy - r * 0.35);
        cairo_line_to(cr, cx + r * 0.85, cy);
        cairo_line_to(cr, cx + r * 0.5, cy + r * 0.35);
        cairo_stroke(cr);
    } else if (strcmp(kind, "suspend") == 0) {
        cairo_push_group(cr);
        color(cr, P->accent);
        cairo_arc(cr, cx, cy, r * 0.8, 0, 2 * G_PI);
        cairo_fill(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_DEST_OUT);
        cairo_arc(cr, cx + r * 0.45, cy - r * 0.35, r * 0.7, 0, 2 * G_PI);
        cairo_fill(cr);
        cairo_pop_group_to_source(cr);
        cairo_paint(cr);
    } else if (strcmp(kind, "reboot") == 0) {
        double start = -G_PI / 3, ax = cx + r * 0.75 * cos(start), ay = cy + r * 0.75 * sin(start);

        cairo_arc(cr, cx, cy, r * 0.75, start, 4 * G_PI / 3);
        cairo_stroke(cr);
        cairo_move_to(cr, ax, ay);
        cairo_line_to(cr, ax + r * 0.5, ay - r * 0.05);
        cairo_move_to(cr, ax, ay);
        cairo_line_to(cr, ax + r * 0.12, ay + r * 0.5);
        cairo_stroke(cr);
    } else { /* poweroff */
        cairo_arc(cr, cx, cy + r * 0.05, r * 0.8, -G_PI / 3, 4 * G_PI / 3);
        cairo_stroke(cr);
        cairo_move_to(cr, cx, cy - r * 0.9);
        cairo_line_to(cr, cx, cy);
        cairo_stroke(cr);
    }
    return FALSE;
}

static void add_class(GtkWidget *widget, const char *name)
{
    gtk_style_context_add_class(gtk_widget_get_style_context(widget), name);
}

static GtkWidget *label(const char *english, const char *class_name)
{
    g_autofree char *text = tr(english);
    GtkWidget *widget = gtk_label_new(text);

    if (class_name != NULL)
        add_class(widget, class_name);
    return widget;
}

static GtkWidget *page(void)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);

    gtk_container_set_border_width(GTK_CONTAINER(box), 22);
    return box;
}

static void show_page(GtkWidget *which, GtkWidget *focus)
{
    gtk_widget_show_all(window);
    gtk_stack_set_visible_child(GTK_STACK(stack), which);
    gtk_widget_grab_focus(focus);
    gtk_window_present(GTK_WINDOW(window));
    confirming = which == confirm_page;
}

static void finish(const Action *action)
{
    result = action->id;
    gtk_widget_destroy(window);
}

static void on_yes(GtkButton *button, gpointer data)
{
    (void)button;
    finish(data);
}

static void on_no(GtkButton *button, gpointer data)
{
    (void)button;
    (void)data;
    show_page(menu_page, first_button);
}

static void choose(const Action *action)
{
    GtkWidget *row, *yes, *no;
    g_autofree char *yes_text = NULL, *no_text = NULL;

    if (action->ask == NULL) {
        finish(action);
        return;
    }
    pending = action;
    if (confirm_page != NULL)
        gtk_widget_destroy(confirm_page);
    confirm_page = page();
    gtk_stack_add_named(GTK_STACK(stack), confirm_page, "confirm");
    gtk_box_pack_start(GTK_BOX(confirm_page), label(action->ask, "q"), FALSE, FALSE, 0);
    row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_set_halign(row, GTK_ALIGN_CENTER);
    yes_text = tr("Yes");
    no_text = tr("Cancel");
    yes = gtk_button_new_with_label(yes_text);
    no = gtk_button_new_with_label(no_text);
    add_class(yes, "yes");
    add_class(no, "no");
    g_signal_connect(yes, "clicked", G_CALLBACK(on_yes), (gpointer)action);
    g_signal_connect(no, "clicked", G_CALLBACK(on_no), NULL);
    gtk_box_pack_start(GTK_BOX(row), no, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(row), yes, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(confirm_page), row, FALSE, FALSE, 0);
    show_page(confirm_page, no); /* Cancel has the focus, never Yes */
}

static void on_action(GtkButton *button, gpointer data)
{
    (void)button;
    choose(data);
}

static void build_menu(void)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);

    menu_page = page();
    gtk_box_pack_start(GTK_BOX(menu_page), label("Nema Desktop: power options", "title"), FALSE, FALSE, 0);
    gtk_widget_set_direction(row, GTK_TEXT_DIR_LTR);
    for (gsize i = 0; i < G_N_ELEMENTS(ACTIONS); i++) {
        const Action *a = &ACTIONS[i];
        GtkWidget *button = gtk_button_new();
        GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
        GtkWidget *icon = gtk_drawing_area_new();
        char key[2] = { g_ascii_toupper(a->key), '\0' };
        GtkWidget *hint = gtk_label_new(key);

        add_class(button, "act");
        if (a->ask != NULL)
            add_class(button, "danger");
        gtk_container_set_border_width(GTK_CONTAINER(box), 12);
        gtk_widget_set_size_request(icon, 64, 56);
        g_signal_connect(icon, "draw", G_CALLBACK(draw_icon), (gpointer)a);
        gtk_box_pack_start(GTK_BOX(box), icon, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(box), label(a->label, NULL), FALSE, FALSE, 0);
        add_class(hint, "hint");
        gtk_box_pack_start(GTK_BOX(box), hint, FALSE, FALSE, 0);
        gtk_container_add(GTK_CONTAINER(button), box);
        g_signal_connect(button, "clicked", G_CALLBACK(on_action), (gpointer)a);
        gtk_box_pack_start(GTK_BOX(row), button, TRUE, TRUE, 0);
        if (first_button == NULL)
            first_button = button;
    }
    gtk_box_pack_start(GTK_BOX(menu_page), row, FALSE, FALSE, 0);
    gtk_stack_add_named(GTK_STACK(stack), menu_page, "menu");
}

static gboolean on_key(GtkWidget *widget, GdkEventKey *event, gpointer data)
{
    const char *name = gdk_keyval_name(event->keyval);

    (void)widget;
    (void)data;
    if (name == NULL)
        return FALSE;
    if (g_getenv("NEMA_DEBUG") != NULL)
        fprintf(stderr, "key %s\n", name);
    if (strcmp(name, "Escape") == 0) {
        gtk_widget_destroy(window);
        return TRUE;
    }
    if (strlen(name) != 1)
        return FALSE;
    if (confirming && g_ascii_tolower(name[0]) == 'y') {
        finish(pending);
        return TRUE;
    }
    for (gsize i = 0; !confirming && i < G_N_ELEMENTS(ACTIONS); i++)
        if (g_ascii_tolower(name[0]) == ACTIONS[i].key) {
            choose(&ACTIONS[i]);
            return TRUE;
        }
    return FALSE;
}

static void style(void)
{
    g_autofree char *css = g_strdup_printf(
        "window { background: %s; border: 1px solid %s; border-radius: 12px; }\n"
        ".title { color: %s; font-size: 15px; font-weight: bold; }\n"
        ".hint { color: %s; font-size: 11px; }\n"
        ".q { color: %s; font-size: 14px; }\n"
        "button.act { background: %s; border: 1px solid %s; border-radius: 10px; color: %s; padding: 0; min-width: 96px; }\n"
        "button.act:hover, button.act:focus { background: %s; border-color: %s; }\n"
        "button.danger:hover, button.danger:focus { border-color: %s; }\n"
        "button.yes { background: %s; color: #fff; border-radius: 8px; padding: 6px 18px; }\n"
        "button.no { background: %s; color: %s; border-radius: 8px; padding: 6px 18px; border: 1px solid %s; }\n",
        P->bg, P->border, P->fg, P->muted, P->fg, P->panel, P->border, P->fg, P->hover, P->accent, P->danger,
        P->danger, P->panel, P->fg, P->border);
    GtkCssProvider *provider = gtk_css_provider_new();

    gtk_css_provider_load_from_data(provider, css, -1, NULL);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(provider),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);
}

static const Action *automatic;

static gboolean auto_finish(gpointer data)
{
    (void)data;
    if (result == NULL)
        finish(automatic);
    return G_SOURCE_REMOVE;
}

static gboolean auto_choose(gpointer data)
{
    (void)data;
    choose(automatic);
    if (result == NULL)
        g_timeout_add(150, auto_finish, NULL);
    return G_SOURCE_REMOVE;
}

int main(int argc, char **argv)
{
    static const char *const rtl[] = { "ar", "he", "fa", "ur", NULL };
    const char *wanted = g_getenv("NEMA_DIALOG_AUTO");

    if (!gtk_init_check(&argc, &argv)) {
        fputs("nema-power-dialog: cannot open the display\n", stderr);
        return 1;
    }
    if (wanted != NULL && *wanted != '\0') {
        for (gsize i = 0; i < G_N_ELEMENTS(ACTIONS); i++)
            if (strcmp(wanted, ACTIONS[i].id) == 0)
                automatic = &ACTIONS[i];
        if (automatic == NULL)
            return 2;
    }
    P = nema_palette();
    language = nema_language();
    if (g_strv_contains(rtl, language))
        gtk_widget_set_default_direction(GTK_TEXT_DIR_RTL);
    window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(window), "Nema");
    gtk_window_set_decorated(GTK_WINDOW(window), FALSE);
    gtk_window_set_resizable(GTK_WINDOW(window), FALSE);
    gtk_window_set_position(GTK_WINDOW(window), GTK_WIN_POS_CENTER);
    gtk_window_set_keep_above(GTK_WINDOW(window), TRUE);
    gtk_window_set_skip_taskbar_hint(GTK_WINDOW(window), TRUE);
    gtk_window_set_type_hint(GTK_WINDOW(window), GDK_WINDOW_TYPE_HINT_DIALOG);
    style();
    stack = gtk_stack_new();
    gtk_container_add(GTK_CONTAINER(window), stack);
    build_menu();
    g_signal_connect(window, "key-press-event", G_CALLBACK(on_key), NULL);
    g_signal_connect(window, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    show_page(menu_page, first_button);
    if (automatic != NULL)
        g_timeout_add(150, auto_choose, NULL);
    gtk_main();
    if (result == NULL)
        return 1;
    puts(result);
    return 0;
}
