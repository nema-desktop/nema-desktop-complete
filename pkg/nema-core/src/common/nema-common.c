#include "nema-common.h"

#include <gio/gio.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

char *nema_config_home(void)
{
    const char *xdg = g_getenv("XDG_CONFIG_HOME");

    if (xdg != NULL && *xdg != '\0')
        return g_strdup(xdg);
    return g_build_filename(g_get_home_dir(), ".config", NULL);
}

char *nema_conf_dir(void)
{
    const char *conf = g_getenv("NEMA_CONF");
    g_autofree char *home = NULL;

    if (conf != NULL && *conf != '\0')
        return g_strdup(conf);
    home = nema_config_home();
    return g_build_filename(home, "nema", NULL);
}

gboolean nema_lang_is_arabic(void)
{
    const char *lang = g_getenv("LANG");

    return lang != NULL && g_str_has_prefix(lang, "ar");
}

static char *text_of(GBytes *bytes)
{
    gsize size = 0;
    const char *data = bytes != NULL ? g_bytes_get_data(bytes, &size) : NULL;

    return data != NULL ? g_utf8_make_valid(data, (gssize)size) : g_strdup("");
}

typedef struct {
    GMainLoop *loop;
    GBytes *out;
    GBytes *err;
    gboolean ok;
} RunState;

static void run_done(GObject *source, GAsyncResult *result, gpointer data)
{
    RunState *state = data;

    state->ok = g_subprocess_communicate_finish(G_SUBPROCESS(source), result,
                                                &state->out, &state->err, NULL);
    g_main_loop_quit(state->loop);
}

static gboolean run_timeout(gpointer data)
{
    g_cancellable_cancel(data);
    return G_SOURCE_REMOVE;
}

int nema_run_full(const char *const *argv, const char *input, guint timeout_s,
                  const char *lc_all, char **out, char **err)
{
    g_autoptr(GBytes) in = NULL;
    g_autoptr(GSubprocessLauncher) launcher = NULL;
    g_autoptr(GSubprocess) process = NULL;
    g_autoptr(GCancellable) cancel = g_cancellable_new();
    g_autoptr(GMainContext) context = g_main_context_new();
    g_autoptr(GError) error = NULL;
    g_autoptr(GSource) timer = NULL;
    RunState state = { NULL, NULL, NULL, FALSE };
    int status = 127;

    launcher = g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                                         G_SUBPROCESS_FLAGS_STDERR_PIPE |
                                         (input != NULL ? G_SUBPROCESS_FLAGS_STDIN_PIPE : 0));
    if (lc_all != NULL)
        g_subprocess_launcher_setenv(launcher, "LC_ALL", lc_all, TRUE);
    if (input != NULL)
        in = g_bytes_new(input, strlen(input));

    /* A private context: our timer and callback must not mix with GTK's. */
    g_main_context_push_thread_default(context);
    process = g_subprocess_launcher_spawnv(launcher, argv, &error);
    if (process != NULL) {
        state.loop = g_main_loop_new(context, FALSE);
        timer = g_timeout_source_new_seconds(timeout_s);
        g_source_set_callback(timer, run_timeout, cancel, NULL);
        g_source_attach(timer, context);
        g_subprocess_communicate_async(process, in, cancel, run_done, &state);
        g_main_loop_run(state.loop);
        g_source_destroy(timer);
        if (!state.ok) {
            g_subprocess_force_exit(process);
            g_subprocess_wait(process, NULL, NULL);
        } else if (g_subprocess_get_if_exited(process)) {
            status = g_subprocess_get_exit_status(process);
        }
        g_main_loop_unref(state.loop);
    }
    g_main_context_pop_thread_default(context);

    if (out != NULL)
        *out = text_of(state.out);
    if (err != NULL)
        *err = state.err == NULL && error != NULL ? g_strdup(error->message) : text_of(state.err);
    g_clear_pointer(&state.out, g_bytes_unref);
    g_clear_pointer(&state.err, g_bytes_unref);
    return status;
}

int nema_run(const char *const *argv, guint timeout_s, gboolean c_locale,
             char **out, char **err)
{
    return nema_run_full(argv, NULL, timeout_s, c_locale ? "C" : NULL, out, err);
}

char *nema_sibling(const char *name)
{
    g_autofree char *exe = g_file_read_link("/proc/self/exe", NULL);

    if (exe != NULL) {
        g_autofree char *dir = g_path_get_dirname(exe);
        char *path = g_build_filename(dir, name, NULL);

        if (g_file_test(path, G_FILE_TEST_IS_REGULAR))
            return path;
        g_free(path);
    }
    return g_strdup(name);
}

static void new_session(gpointer data)
{
    (void)data;
    (void)setsid();
}

gboolean nema_spawn_detached(const char *const *argv)
{
    g_autoptr(GError) error = NULL;

    /* GLib does not modify argv; the cast only matches its old signature. */
    if (!g_spawn_async(NULL, (char **)(uintptr_t)argv, NULL, G_SPAWN_SEARCH_PATH,
                       new_session, NULL, NULL, &error)) {
        g_printerr("%s: %s\n", argv[0], error->message);
        return FALSE;
    }
    return TRUE;
}
