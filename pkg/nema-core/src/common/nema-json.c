#include "nema-json.h"

#include <string.h>

#define MAX_DEPTH 64

/* The parser is recursive: a file of 100000 '[' would overflow the stack. */
static gboolean shallow(const char *text, gsize length)
{
    gboolean quoted = FALSE;
    int depth = 0;

    for (gsize i = 0; i < length; i++) {
        char c = text[i];

        if (quoted) {
            if (c == '\\')
                i++;
            else if (c == '"')
                quoted = FALSE;
        } else if (c == '"') {
            quoted = TRUE;
        } else if (c == '/') {
            return FALSE; /* comments are not JSON and would hide quotes */
        } else if (c == '[' || c == '{') {
            if (++depth > MAX_DEPTH)
                return FALSE;
        } else if (c == ']' || c == '}') {
            depth--;
        }
    }
    return TRUE;
}

JsonObject *nema_json_load(const char *path)
{
    g_autofree char *text = NULL;
    g_autoptr(JsonParser) parser = json_parser_new();
    gsize length = 0;
    JsonNode *root;

    if (!g_file_get_contents(path, &text, &length, NULL) ||
        !g_utf8_validate(text, (gssize)length, NULL) || !shallow(text, length) ||
        !json_parser_load_from_data(parser, text, (gssize)length, NULL))
        return json_object_new();
    root = json_parser_get_root(parser);
    if (root == NULL || !JSON_NODE_HOLDS_OBJECT(root))
        return json_object_new();
    return json_object_ref(json_node_get_object(root));
}

gboolean nema_json_save(const char *path, JsonObject *object)
{
    g_autofree char *dir = g_path_get_dirname(path);
    g_autoptr(JsonGenerator) generator = json_generator_new();
    g_autoptr(JsonNode) root = json_node_new(JSON_NODE_OBJECT);
    g_autofree char *text = NULL;
    g_autoptr(GError) error = NULL;

    json_node_set_object(root, object);
    json_generator_set_root(generator, root);
    json_generator_set_pretty(generator, TRUE);
    json_generator_set_indent(generator, 1);
    text = json_generator_to_data(generator, NULL);
    if (g_mkdir_with_parents(dir, 0777) != 0 || !g_file_set_contents(path, text, -1, &error)) {
        g_printerr("cannot write %s%s%s\n", path, error ? ": " : "", error ? error->message : "");
        return FALSE;
    }
    return TRUE;
}

const char *nema_json_string(JsonObject *object, const char *name)
{
    JsonNode *node = json_object_get_member(object, name);

    if (node == NULL || !JSON_NODE_HOLDS_VALUE(node) || json_node_get_value_type(node) != G_TYPE_STRING)
        return NULL;
    return json_node_get_string(node);
}
