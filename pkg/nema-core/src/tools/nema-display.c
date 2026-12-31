/* nema-display: keep the screen layout across logins.  save | restore | forget
 * A layout is stored per set of connected outputs. */
#include "nema-common.h"
#include "nema-display-logic.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

static int xrandr(const char *const *argv, char **out)
{
    g_autofree char *err = NULL;
    int code = nema_run(argv, 30, TRUE, out, &err);

    if (code == 127)
        g_printerr("nema-display: xrandr: %s\n", err);
    return code;
}

static int restore(GPtrArray *outputs, JsonObject *data, const char *key)
{
    JsonNode *node = json_object_get_member(data, key);
    g_autoptr(GPtrArray) args = NULL;
    const char *automatic[] = { "xrandr", "--auto", NULL };

    if (node == NULL || !JSON_NODE_HOLDS_OBJECT(node))
        return 0;
    args = nema_restore_args(outputs, json_node_get_object(node));
    if (args->len == 0)
        return 0;
    g_ptr_array_insert(args, 0, g_strdup("xrandr"));
    g_ptr_array_add(args, NULL);
    if (xrandr((const char *const *)args->pdata, NULL) != 0) {
        (void)xrandr(automatic, NULL);
        return 1;
    }
    return 0;
}

static int save(const char *path, GPtrArray *outputs, JsonObject *data, const char *key)
{
    gboolean lit = FALSE;

    for (guint i = 0; i < outputs->len; i++) {
        const NemaOutput *o = g_ptr_array_index(outputs, i);

        lit = lit || (o->active && o->mode != NULL);
    }
    if (!lit)
        return 3;
    json_object_set_object_member(data, key, nema_layout(outputs));
    return nema_json_save(path, data) ? 0 : 1;
}

int main(int argc, char **argv)
{
    const char *command = argc > 1 ? argv[1] : "";
    const char *query[] = { "xrandr", "--query", NULL };
    g_autofree char *config = nema_config_home();
    g_autofree char *path = g_build_filename(config, "nema", "displays.json", NULL);
    g_autofree char *out = NULL;
    g_autofree char *key = NULL;
    g_autoptr(GPtrArray) outputs = NULL;
    g_autoptr(JsonObject) data = NULL;
    int code;

    if (strcmp(command, "save") != 0 && strcmp(command, "restore") != 0 && strcmp(command, "forget") != 0) {
        fputs("usage: nema-display save|restore|forget\n", stderr);
        return 2;
    }
    if (strcmp(command, "forget") == 0)
        return remove(path) == 0 || errno == ENOENT ? 0 : 1;
    code = xrandr(query, &out);
    outputs = nema_parse_outputs(out);
    if (code != 0 || outputs->len == 0)
        return 3;
    data = nema_json_load(path);
    key = nema_outputs_key(outputs);
    return strcmp(command, "save") == 0 ? save(path, outputs, data, key) : restore(outputs, data, key);
}
