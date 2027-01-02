#include "nema-files.h"
#include <locale.h>

#ifndef LOCALEDIR
#define LOCALEDIR "/usr/share/locale"
#endif

/* Arabic, Hebrew, Persian and Urdu read right to left. GTK normally knows this from its own
 * translations; this makes sure of it when they are missing. */
static gboolean language_is_rtl(void)
{
    const char *const *names = g_get_language_names();
    for (; *names; names++) {
        if (!strcmp(*names, "C") || !strcmp(*names, "POSIX"))
            continue;
        return g_str_has_prefix(*names, "ar") || g_str_has_prefix(*names, "he") ||
               g_str_has_prefix(*names, "fa") || g_str_has_prefix(*names, "ur");
    }
    return FALSE;
}

static gboolean desktop_mode;

static void on_activate(GtkApplication *app)
{
    if (desktop_mode) {
        static gboolean made;       /* one desktop is enough, whatever happens on a second start */
        if (!made)
            nf_desktop_new(app);
        made = TRUE;
        return;
    }
    GFile *home = g_file_new_for_path(g_get_home_dir());
    nf_window_new(app, home);
    g_object_unref(home);
}

static void on_open(GtkApplication *app, GFile **files, int n, const char *hint)
{
    (void)hint;
    for (int i = 0; i < n; i++)
        nf_window_new(app, files[i]);
}

/* Nema Files stays running, and GTK reads its settings files only at start: watch the files
 * that Nema Settings and nema-theme write, and apply them to the open windows. */
static void apply_look(void) {
    static const char *const keys[] = { "gtk-theme-name", "gtk-icon-theme-name", "gtk-font-name",
        "gtk-cursor-theme-name" };
    GtkSettings *st = gtk_settings_get_default();
    const char *conf = g_get_user_config_dir();
    char *ini = g_build_filename(conf, "gtk-3.0", "settings.ini", NULL);
    char *css = g_build_filename(conf, "gtk-3.0", "gtk.css", NULL);
    char *modefile = g_build_filename(conf, "nema", "theme-mode", NULL), *mode = NULL, *name = NULL;
    GKeyFile *kf = g_key_file_new();
    static GtkCssProvider *provider;

    if (g_key_file_load_from_file(kf, ini, G_KEY_FILE_NONE, NULL))
        for (gsize k = 0; k < G_N_ELEMENTS(keys); k++) {
            char *v = g_key_file_get_string(kf, "Settings", keys[k], NULL);
            if (v && *v) g_object_set(st, keys[k], v, NULL);
            g_free(v);
        }
    g_file_get_contents(modefile, &mode, NULL, NULL);
    gboolean light = mode && g_str_has_prefix(mode, "light");
    g_object_set(st, "gtk-application-prefer-dark-theme", !light, NULL);
    g_object_get(st, "gtk-theme-name", &name, NULL);
    /* a theme that is dark by name ignores the switch above */
    if (light && name && (g_str_has_suffix(name, "-dark") || g_str_has_suffix(name, "-Dark"))) {
        name[strlen(name) - 5] = 0;
        g_object_set(st, "gtk-theme-name", name, NULL);
    }
    if (!provider) {        /* the accent colour lives in the user's gtk.css */
        provider = gtk_css_provider_new();
        gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(provider),
                                                  GTK_STYLE_PROVIDER_PRIORITY_USER + 1);
    }
    if (g_file_test(css, G_FILE_TEST_EXISTS)) gtk_css_provider_load_from_path(provider, css, NULL);
    else gtk_css_provider_load_from_data(provider, "", -1, NULL);
    g_key_file_free(kf); g_free(ini); g_free(css); g_free(modefile); g_free(mode); g_free(name);
}
static guint look_pending;
static gboolean look_later(gpointer data) { look_pending = 0; apply_look(); return G_SOURCE_REMOVE; }
static void on_look_changed(GFileMonitor *m, GFile *file, GFile *other, GFileMonitorEvent ev, gpointer data) {
    if (!look_pending) look_pending = g_timeout_add(300, look_later, NULL);   /* several files change together */
}
static void on_startup(GApplication *app, gpointer data) {
    static const char *const dirs[] = { "gtk-3.0", "nema" };
    for (gsize k = 0; k < G_N_ELEMENTS(dirs); k++) {
        char *path = g_build_filename(g_get_user_config_dir(), dirs[k], NULL);
        g_mkdir_with_parents(path, 0700);
        GFile *file = g_file_new_for_path(path);
        /* the folders, not the files: editors replace a file by renaming a new one over it */
        GFileMonitor *m = g_file_monitor_directory(file, G_FILE_MONITOR_WATCH_MOVES, NULL, NULL);
        if (m) g_signal_connect(m, "changed", G_CALLBACK(on_look_changed), NULL);
        g_object_unref(file); g_free(path);
    }
    apply_look();
}

int main(int argc, char **argv)
{
    setlocale(LC_ALL, "");
    const char *dir = g_getenv("NEMA_FILES_LOCALEDIR");   /* for trying a translation before installing it */
    bindtextdomain("nema-files", dir ? dir : LOCALEDIR);
    bind_textdomain_codeset("nema-files", "UTF-8");
    textdomain("nema-files");

    gtk_init(NULL, NULL);
    if (language_is_rtl())
        gtk_widget_set_default_direction(GTK_TEXT_DIR_RTL);
    nf_settings_load();

    /* nema-files --desktop: show the icons of ~/Desktop. A separate program instance, so that it can run
     * next to normal windows; start it from the session (see nema-files-desktop.desktop). */
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--desktop")) {
            desktop_mode = TRUE;
            memmove(&argv[i], &argv[i + 1], (argc - i) * sizeof(char *));
            argc--;
            break;
        }

    GtkApplication *app = gtk_application_new(desktop_mode ? "org.helwan.NemaFiles.Desktop" : "org.helwan.NemaFiles",
                                              G_APPLICATION_HANDLES_OPEN);
    g_signal_connect(app, "startup", G_CALLBACK(on_startup), NULL);
    g_signal_connect(app, "activate", G_CALLBACK(on_activate), NULL);
    g_signal_connect(app, "open", G_CALLBACK(on_open), NULL);
    if (!desktop_mode)
        nf_trash_autoclean();      /* Edit > Auto-Empty Trash: items older than N days go */
    int status = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    return status;
}
