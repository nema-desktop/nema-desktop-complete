#include "nema-autostart-logic.h"
#include "nema-common.h"
#include "nema-words.h"

#include <json-glib/json-glib.h>
#include <string.h>
#include <unistd.h>

/* Capabilities of well-known programs that do not declare X-Nema-Provides themselves. This
 * avoids two compositors, two notification daemons, two authentication agents... */
static const char *const KNOWN[][2] = {
    { "picom", "compositor" }, { "compton", "compositor" }, { "xcompmgr", "compositor" },
    { "dunst", "notifications" }, { "mako", "notifications" }, { "xfce4-notifyd", "notifications" },
    { "volumeicon", "volume" }, { "pasystray", "volume" }, { "pa-applet", "volume" },
    { "nm-applet", "network-applet" },
    { "polkit-gnome-authentication-agent-1", "polkit" }, { "lxpolkit", "polkit" },
    { "polkit-mate-authentication-agent-1", "polkit" }, { "xfce-polkit", "polkit" },
    { "lxqt-policykit-agent", "polkit" }, { "nema-polkit-agent", "polkit" },
};

static const char *env_or(const char *name, const char *fallback)
{
    const char *value = g_getenv(name);

    return value != NULL && *value != '\0' ? value : fallback;
}

static GHashTable *parse(const char *path)
{
    GHashTable *entry = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    g_autofree char *raw = NULL, *text = NULL;
    g_auto(GStrv) lines = NULL;
    gsize size = 0;
    gboolean inside = FALSE;

    if (!g_file_test(path, G_FILE_TEST_IS_REGULAR) || !g_file_get_contents(path, &raw, &size, NULL))
        return entry;
    text = g_utf8_make_valid(raw, (gssize)size);
    lines = g_strsplit(text, "\n", -1);
    for (gsize i = 0; lines[i] != NULL; i++) {
        char *line = g_strstrip(lines[i]), *eq;

        if (*line == '[') {
            inside = strcmp(line, "[Desktop Entry]") == 0;
        } else if (inside && *line != '#' && (eq = strchr(line, '=')) != NULL) {
            *eq = '\0';
            if (strchr(line, '[') == NULL) /* ignore translated keys */
                g_hash_table_replace(entry, g_strdup(g_strstrip(line)), g_strdup(g_strstrip(eq + 1)));
        }
    }
    return entry;
}

static const char *key(const NemaComponent *c, const char *name)
{
    const char *value = g_hash_table_lookup(c->entry, name);

    return value != NULL ? value : "";
}

static int to_int(const char *text, int fallback)
{
    g_autofree char *clean = g_strstrip(g_strdup(text));
    char *end = NULL;
    gint64 value = g_ascii_strtoll(clean, &end, 10);

    return end == clean || *end != '\0' ? fallback : (int)CLAMP(value, -1000000, 1000000);
}

/* the words of a list separated by ; or , */
static char **split_list(const char *value)
{
    g_auto(GStrv) parts = g_strsplit_set(value, ";,", -1);
    GPtrArray *out = g_ptr_array_new();

    for (gsize i = 0; parts[i] != NULL; i++)
        if (*parts[i] != '\0')
            g_ptr_array_add(out, g_strdup(parts[i]));
    g_ptr_array_add(out, NULL);
    return (char **)g_ptr_array_free(out, FALSE);
}

static NemaComponent *component_new(const char *id, const char *path)
{
    NemaComponent *c = g_new0(NemaComponent, 1);
    g_autoptr(GString) digits = g_string_new(NULL);

    c->id = g_strdup(id);
    c->path = g_strdup(path);
    c->entry = parse(path);
    c->argv = nema_exec_words(key(c, "Exec"));
    if (c->argv == NULL)
        c->argv = g_new0(char *, 1);
    c->priority = to_int(key(c, "X-Nema-Priority"), 50);
    c->phase = to_int(key(c, "X-Nema-Phase"), 2);
    c->restart = g_ascii_strcasecmp(key(c, "X-Nema-Restart"), "true") == 0;
    for (const char *p = key(c, "X-GNOME-Autostart-Delay"); *p != '\0'; p++)
        if (g_ascii_isdigit(*p))
            g_string_append_c(digits, *p);
    c->delay = to_int(digits->str, 0);
    c->provides = split_list(key(c, "X-Nema-Provides"));
    if (c->provides[0] == NULL && c->argv[0] != NULL) {
        g_autofree char *program = g_path_get_basename(c->argv[0]);

        for (gsize i = 0; i < G_N_ELEMENTS(KNOWN); i++)
            if (strcmp(program, KNOWN[i][0]) == 0) {
                const char *const one[] = { KNOWN[i][1], NULL };

                g_strfreev(c->provides);
                c->provides = g_strdupv((char **)one);
                break;
            }
    }
    return c;
}

static void component_free(gpointer data)
{
    NemaComponent *c = data;

    if (c == NULL)
        return;
    g_free(c->id);
    g_free(c->path);
    g_hash_table_destroy(c->entry);
    g_strfreev(c->argv);
    g_strfreev(c->provides);
    g_free(c);
}

static gboolean installed(const char *program)
{
    g_auto(GStrv) folders = NULL;

    if (program == NULL || *program == '\0')
        return FALSE;
    if (strchr(program, '/') != NULL)
        return access(program, X_OK) == 0;
    folders = g_strsplit(env_or("PATH", ""), ":", -1);
    for (gsize i = 0; folders[i] != NULL; i++) {
        g_autofree char *path = NULL;

        if (*folders[i] == '\0')
            continue;
        path = g_build_filename(folders[i], program, NULL);
        if (access(path, X_OK) == 0)
            return TRUE;
    }
    return FALSE;
}

/* NEMA_DISABLE names a component by id, program, id without "nema-", or capability */
static gboolean is_disabled(const NemaComponent *c)
{
    g_auto(GStrv) words = g_strsplit_set(env_or("NEMA_DISABLE", ""), " \t\r\n", -1);
    g_autofree char *program = c->argv[0] != NULL ? g_path_get_basename(c->argv[0]) : g_strdup("");
    const char *at = strstr(c->id, "nema-");
    /* the id without its first "nema-" (printf, not strdup: newer analyzers think strdup can give NULL) */
    g_autofree char *shorter = at != NULL ? g_strdup_printf("%.*s%s", (int)(at - c->id), c->id, at + 5)
                                          : g_strdup_printf("%s", c->id);

    for (gsize i = 0; words[i] != NULL; i++)
        if (*words[i] != '\0' && (strcmp(words[i], c->id) == 0 || strcmp(words[i], program) == 0
            || strcmp(words[i], shorter) == 0 || g_strv_contains((const char *const *)c->provides, words[i])))
            return TRUE;
    return FALSE;
}

static gboolean shares(char **list, char **current)
{
    for (gsize i = 0; list[i] != NULL; i++)
        if (g_strv_contains((const char *const *)current, list[i]))
            return TRUE;
    return FALSE;
}

/* NULL when the component may start in this session, else why not */
static char *refusal(const NemaComponent *c)
{
    const char *type = g_hash_table_lookup(c->entry, "Type");
    g_auto(GStrv) current = g_strsplit(env_or("XDG_CURRENT_DESKTOP", ""), ":", -1);
    g_auto(GStrv) only = split_list(key(c, "OnlyShowIn"));
    g_auto(GStrv) nots = split_list(key(c, "NotShowIn"));

    if (type != NULL && strcmp(type, "Application") != 0)
        return g_strdup("not an application");
    if (g_ascii_strcasecmp(key(c, "Hidden"), "true") == 0)
        return g_strdup("hidden");
    if (g_ascii_strcasecmp(key(c, "X-GNOME-Autostart-enabled"), "false") == 0)
        return g_strdup("disabled in its file");
    if (is_disabled(c))
        return g_strdup("disabled by the user (NEMA_DISABLE)");
    if (only[0] != NULL && !shares(only, current)) {
        g_autofree char *list = g_strjoinv(";", only);

        return g_strconcat("only for ", list, NULL);
    }
    if (nots[0] != NULL && shares(nots, current)) {
        g_autofree char *list = g_strjoinv(";", nots);

        return g_strconcat("not for ", list, NULL);
    }
    if (c->argv[0] == NULL)
        return g_strdup("no Exec");
    if (*key(c, "TryExec") != '\0' && !installed(key(c, "TryExec")))
        return g_strdup_printf("%s is not installed", key(c, "TryExec"));
    if (!installed(c->argv[0]))
        return g_strdup_printf("%s is not installed", c->argv[0]);
    return NULL;
}

static int by_string(gconstpointer a, gconstpointer b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

GPtrArray *nema_components_collect(void)
{
    g_autoptr(GPtrArray) folders = g_ptr_array_new_with_free_func(g_free);
    g_autoptr(GHashTable) found = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    g_auto(GStrv) system = g_strsplit(env_or("XDG_CONFIG_DIRS", "/etc/xdg"), ":", -1);
    g_autofree char *config = nema_config_home();
    GPtrArray *out = g_ptr_array_new_with_free_func(component_free);
    GHashTableIter iter;
    gpointer id, path;

    g_ptr_array_add(folders, g_strdup(env_or("NEMA_COMPONENTS_DIR", "/usr/share/nema/autostart")));
    for (int i = (int)g_strv_length(system) - 1; i >= 0; i--)
        if (*system[i] != '\0')
            g_ptr_array_add(folders, g_build_filename(system[i], "autostart", NULL));
    g_ptr_array_add(folders, g_build_filename(config, "autostart", NULL));
    for (guint i = 0; i < folders->len; i++) {
        const char *folder = g_ptr_array_index(folders, i);
        g_autoptr(GDir) dir = g_dir_open(folder, 0, NULL);
        g_autoptr(GPtrArray) names = g_ptr_array_new_with_free_func(g_free);
        const char *name;

        while (dir != NULL && (name = g_dir_read_name(dir)) != NULL)
            if (g_str_has_suffix(name, ".desktop"))
                g_ptr_array_add(names, g_strdup(name));
        g_ptr_array_sort(names, by_string);
        for (guint k = 0; k < names->len; k++) {
            const char *file = g_ptr_array_index(names, k);

            g_hash_table_replace(found, g_strndup(file, strlen(file) - 8), g_build_filename(folder, file, NULL));
        }
    }
    g_hash_table_iter_init(&iter, found);
    while (g_hash_table_iter_next(&iter, &id, &path))
        g_ptr_array_add(out, component_new(id, path));
    return out;
}

static int start_order(gconstpointer a, gconstpointer b)
{
    const NemaComponent *x = *(NemaComponent *const *)a, *y = *(NemaComponent *const *)b;

    if (x->phase != y->phase)
        return x->phase < y->phase ? -1 : 1;
    if (x->priority != y->priority)
        return x->priority > y->priority ? -1 : 1;
    return strcmp(x->id, y->id);
}

static void step_free(gpointer data)
{
    NemaStep *s = data;

    component_free(s->comp);
    g_free(s->reason);
    g_free(s);
}

GPtrArray *nema_components_plan(GPtrArray *components)
{
    GPtrArray *out = g_ptr_array_new_with_free_func(step_free);
    g_autoptr(GHashTable) provided = g_hash_table_new(g_str_hash, g_str_equal);
    g_autoptr(GHashTable) seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);

    g_ptr_array_sort(components, start_order);
    g_ptr_array_set_free_func(components, NULL);
    for (guint i = 0; i < components->len; i++) {
        NemaComponent *c = g_ptr_array_index(components, i);
        g_autofree char *command = g_strjoinv("\x1f", c->argv);
        char *reason = refusal(c);
        NemaStep *step = g_new0(NemaStep, 1);

        if (reason == NULL) {
            GString *clash = g_string_new(NULL);
            const char *first = NULL;
            guint taken = 0, all = g_strv_length(c->provides);

            for (guint k = 0; k < all; k++) {
                const char *owner = g_hash_table_lookup(provided, c->provides[k]);

                if (owner == NULL)
                    continue;
                if (first == NULL)
                    first = owner;
                g_string_append_printf(clash, "%s%s", taken > 0 ? "," : "", c->provides[k]);
                taken++;
            }
            if (all > 0 && taken == all)
                reason = g_strdup_printf("%s is already provided by %s", clash->str, first);
            else if (g_hash_table_contains(seen, command))
                reason = g_strdup("the same command is already started");
            g_string_free(clash, TRUE);
        }
        step->comp = c;
        step->start = reason == NULL;
        step->reason = reason != NULL ? reason : g_strdup("ok");
        if (step->start) {
            for (guint k = 0; c->provides[k] != NULL; k++)
                if (!g_hash_table_contains(provided, c->provides[k]))
                    g_hash_table_insert(provided, c->provides[k], c->id);
            g_hash_table_add(seen, g_steal_pointer(&command));
        }
        g_ptr_array_add(out, step);
    }
    g_ptr_array_set_size(components, 0);
    return out;
}

gboolean nema_provides(const char *capability)
{
    g_autoptr(GPtrArray) components = nema_components_collect();
    g_autoptr(GPtrArray) plan = nema_components_plan(components);

    for (guint i = 0; i < plan->len; i++) {
        const NemaStep *s = g_ptr_array_index(plan, i);

        if (s->start && g_strv_contains((const char *const *)s->comp->provides, capability))
            return TRUE;
    }
    return FALSE;
}

/* ------------------------------------------------------------- running */

static void item_free(gpointer data)
{
    NemaItem *item = data;

    g_free(item->reason);
    g_free(item);
}

NemaRunner *nema_runner_new(const NemaHost *host)
{
    NemaRunner *r = g_new0(NemaRunner, 1);

    r->host = *host;
    r->items = g_ptr_array_new_with_free_func(item_free);
    return r;
}

void nema_runner_free(NemaRunner *r)
{
    g_ptr_array_unref(r->items);
    g_free(r);
}

static void set_state(NemaItem *item, const char *state, char *reason)
{
    item->state = state;
    g_free(item->reason);
    item->reason = reason;
}

static void note(NemaRunner *r, char *text)
{
    r->host.log(text, r->host.data);
    g_free(text);
}

static void start(NemaRunner *r, NemaItem *item)
{
    g_autoptr(GError) error = NULL;
    g_autofree char *command = g_strjoinv(" ", item->comp->argv);
    pid_t pid = r->host.spawn(item->comp, r->host.data, &error);

    if (pid <= 0) {
        item->pid = 0;
        set_state(item, "failed", g_strdup(error != NULL ? error->message : "cannot start"));
        note(r, g_strdup_printf("failed to start %s: %s", item->comp->id, item->reason));
        return;
    }
    item->pid = pid;
    if (item->n_starts == (int)G_N_ELEMENTS(item->starts)) {
        memmove(item->starts, item->starts + 1, sizeof item->starts - sizeof item->starts[0]);
        item->n_starts--;
    }
    item->starts[item->n_starts++] = r->host.clock(r->host.data);
    set_state(item, "running", g_strdup(""));
    note(r, g_strdup_printf("started %s: %s", item->comp->id, command));
}

void nema_runner_add(NemaRunner *r, const NemaStep *step)
{
    NemaItem *item = g_new0(NemaItem, 1);

    item->comp = step->comp;
    item->state = "skipped";
    item->reason = g_strdup(step->reason);
    g_ptr_array_add(r->items, item);
    if (step->start)
        start(r, item);
}

void nema_runner_tick(NemaRunner *r)
{
    double now = r->host.clock(r->host.data);

    for (guint i = 0; i < r->items->len; i++) {
        NemaItem *item = g_ptr_array_index(r->items, i);
        int code = 0, recent = 0;

        if (item->pid == 0 || item->gave_up || !r->host.poll(item->pid, r->host.data, &code))
            continue;
        item->pid = 0;
        if (!item->comp->restart) {
            set_state(item, "exited", g_strdup_printf("exit status %d", code));
            continue;
        }
        for (int k = 0; k < item->n_starts; k++)
            if (now - item->starts[k] < NEMA_RESTART_WINDOW)
                item->starts[recent++] = item->starts[k];
        item->n_starts = recent;
        if (recent >= NEMA_RESTART_LIMIT) {
            set_state(item, "gave up", g_strdup_printf("crashed %d times in a minute", recent));
            item->gave_up = TRUE;
            note(r, g_strdup_printf("giving up on %s: %s", item->comp->id, item->reason));
            continue;
        }
        note(r, g_strdup_printf("%s exited (%d); restarting", item->comp->id, code));
        start(r, item);
    }
}

char *nema_runner_status(const NemaRunner *r)
{
    g_autoptr(JsonBuilder) b = json_builder_new();
    g_autoptr(JsonGenerator) gen = json_generator_new();
    g_autoptr(JsonNode) root = NULL;

    json_builder_begin_object(b);
    for (guint i = 0; i < r->items->len; i++) {
        const NemaItem *item = g_ptr_array_index(r->items, i);

        json_builder_set_member_name(b, item->comp->id);
        json_builder_begin_object(b);
        json_builder_set_member_name(b, "state");
        json_builder_add_string_value(b, item->state);
        json_builder_set_member_name(b, "reason");
        json_builder_add_string_value(b, item->reason);
        json_builder_set_member_name(b, "pid");
        if (item->pid != 0)
            json_builder_add_int_value(b, item->pid);
        else
            json_builder_add_null_value(b);
        json_builder_set_member_name(b, "restarts");
        json_builder_add_int_value(b, MAX(0, item->n_starts - 1));
        json_builder_set_member_name(b, "provides");
        json_builder_begin_array(b);
        for (guint k = 0; item->comp->provides[k] != NULL; k++)
            json_builder_add_string_value(b, item->comp->provides[k]);
        json_builder_end_array(b);
        json_builder_end_object(b);
    }
    json_builder_end_object(b);
    root = json_builder_get_root(b);
    json_generator_set_root(gen, root);
    json_generator_set_pretty(gen, TRUE);
    return json_generator_to_data(gen, NULL);
}
