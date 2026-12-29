#include "nema-display-logic.h"

#include <string.h>

static void output_free(gpointer data)
{
    NemaOutput *o = data;

    g_free(o->name);
    g_free(o->pos);
    g_free(o->rotate);
    g_free(o->mode);
    g_free(o->rate);
    g_ptr_array_unref(o->modes);
    g_free(o);
}

static int find(GPtrArray *outputs, const char *name)
{
    for (guint i = 0; i < outputs->len; i++)
        if (strcmp(((NemaOutput *)g_ptr_array_index(outputs, i))->name, name) == 0)
            return (int)i;
    return -1;
}

/* "+1920", "+-1920" and "-1920" as numbers. */
static int offset(const char *text)
{
    return (int)CLAMP(g_ascii_strtoll(text[0] == '+' ? text + 1 : text, NULL, 10), -1000000, 1000000);
}

/* A group of a match, or NULL when it did not take part. */
static char *group(const GMatchInfo *match, int n)
{
    int start = -1;

    if (!g_match_info_fetch_pos(match, n, &start, NULL) || start < 0)
        return NULL;
    return g_match_info_fetch(match, n);
}

GPtrArray *nema_parse_outputs(const char *text)
{
    GPtrArray *outputs = g_ptr_array_new_with_free_func(output_free);
    g_autoptr(GRegex) head_re = g_regex_new(
        "^(\\S+) (connected|disconnected)( primary)?"
        "(?: (\\d+x\\d+)(\\+-?\\d+|-\\d+)(\\+-?\\d+|-\\d+)( left| right| inverted)?)?",
        G_REGEX_ANCHORED, 0, NULL);
    g_autoptr(GRegex) geometry_re = g_regex_new(" \\d+x\\d+[+-]", 0, 0, NULL);
    g_autoptr(GRegex) mode_re = g_regex_new("^\\s+(\\d+x\\d+)\\s+(.*)$", G_REGEX_ANCHORED, 0, NULL);
    g_autoptr(GRegex) rate_re = g_regex_new("(\\d+\\.\\d+)\\s?\\*", 0, 0, NULL);
    g_auto(GStrv) lines = g_strsplit(text, "\n", -1);
    NemaOutput *cur = NULL;

    for (char **line = lines; *line != NULL; line++) {
        g_autoptr(GMatchInfo) head = NULL;
        g_autoptr(GMatchInfo) mode = NULL;
        gsize len = strlen(*line);

        if (len > 0 && (*line)[len - 1] == '\r')
            (*line)[len - 1] = '\0';
        if (g_regex_match(head_re, *line, 0, &head)) {
            g_autofree char *status = g_match_info_fetch(head, 2);
            g_autofree char *size = group(head, 4);
            g_autofree char *before = g_strndup(*line, strcspn(*line, "("));

            cur = NULL;
            if (strcmp(status, "connected") != 0)
                continue;
            /* a lit screen whose place cannot be read must not be taken for a dark one */
            if (size == NULL && g_regex_match(geometry_re, before, 0, NULL)) {
                g_ptr_array_set_size(outputs, 0);
                return outputs;
            }
            {
                g_autofree char *name = g_match_info_fetch(head, 1);
                g_autofree char *primary = group(head, 3);
                g_autofree char *rotate = group(head, 7);
                int old = find(outputs, name);

                cur = g_new0(NemaOutput, 1);
                cur->name = g_strdup(name);
                cur->primary = primary != NULL;
                cur->active = size != NULL;
                if (size != NULL) {
                    g_autofree char *x = g_match_info_fetch(head, 5);
                    g_autofree char *y = g_match_info_fetch(head, 6);

                    cur->pos = g_strdup_printf("%dx%d", offset(x), offset(y));
                }
                cur->rotate = g_strdup(rotate != NULL ? rotate + 1 : "normal");
                cur->modes = g_ptr_array_new_with_free_func(g_free);
                if (old >= 0) {
                    output_free(g_ptr_array_index(outputs, (guint)old));
                    g_ptr_array_index(outputs, (guint)old) = cur;
                } else {
                    g_ptr_array_add(outputs, cur);
                }
            }
            continue;
        }
        if (cur != NULL && g_regex_match(mode_re, *line, 0, &mode)) {
            g_autofree char *rest = g_match_info_fetch(mode, 2);
            g_autoptr(GMatchInfo) rate = NULL;

            g_ptr_array_add(cur->modes, g_match_info_fetch(mode, 1));
            if (g_regex_match(rate_re, rest, 0, &rate)) {
                g_free(cur->mode);
                g_free(cur->rate);
                cur->mode = g_match_info_fetch(mode, 1);
                cur->rate = g_match_info_fetch(rate, 1);
            }
        }
    }
    return outputs;
}

static int by_name(gconstpointer a, gconstpointer b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

char *nema_outputs_key(GPtrArray *outputs)
{
    g_autoptr(GPtrArray) names = g_ptr_array_new();
    GString *key = g_string_new(NULL);

    for (guint i = 0; i < outputs->len; i++)
        g_ptr_array_add(names, ((NemaOutput *)g_ptr_array_index(outputs, i))->name);
    g_ptr_array_sort(names, by_name);
    for (guint i = 0; i < names->len; i++)
        g_string_append_printf(key, "%s%s", i ? "+" : "", (const char *)g_ptr_array_index(names, i));
    return g_string_free(key, FALSE);
}

static void set_string(JsonObject *object, const char *name, const char *value)
{
    if (value != NULL)
        json_object_set_string_member(object, name, value);
    else
        json_object_set_null_member(object, name);
}

JsonObject *nema_layout(GPtrArray *outputs)
{
    JsonObject *layout = json_object_new();

    for (guint i = 0; i < outputs->len; i++) {
        const NemaOutput *o = g_ptr_array_index(outputs, i);
        JsonObject *entry = json_object_new();

        json_object_set_boolean_member(entry, "primary", o->primary);
        json_object_set_boolean_member(entry, "active", o->active);
        set_string(entry, "pos", o->pos);
        set_string(entry, "rotate", o->rotate);
        set_string(entry, "mode", o->mode);
        set_string(entry, "rate", o->rate);
        json_object_set_object_member(layout, o->name, entry);
    }
    return layout;
}

static gboolean boolean(JsonObject *object, const char *name, gboolean *value)
{
    JsonNode *node = json_object_get_member(object, name);

    if (node == NULL || !JSON_NODE_HOLDS_VALUE(node) || json_node_get_value_type(node) != G_TYPE_BOOLEAN)
        return FALSE;
    *value = json_node_get_boolean(node);
    return TRUE;
}

static gboolean like(const char *value, const char *pattern)
{
    g_autofree char *whole = g_strdup_printf("^(?:%s)\\z", pattern);

    return value != NULL && g_regex_match_simple(whole, value, 0, 0);
}

/* One saved output, as `save` writes it; the file may be damaged or edited by hand. */
static JsonObject *valid_entry(JsonObject *saved, const char *name)
{
    static const char *const turns[] = { "normal", "left", "right", "inverted", NULL };
    JsonNode *node = json_object_get_member(saved, name);
    JsonNode *rate;
    JsonObject *entry;
    gboolean active, primary;
    const char *rotate;

    if (node == NULL || !JSON_NODE_HOLDS_OBJECT(node))
        return NULL;
    entry = json_node_get_object(node);
    if (!boolean(entry, "active", &active))
        return NULL;
    if (!active)
        return entry;
    rate = json_object_get_member(entry, "rate");
    rotate = nema_json_string(entry, "rotate");
    if (!like(nema_json_string(entry, "mode"), "\\d{1,5}x\\d{1,5}") ||
        !like(nema_json_string(entry, "pos"), "-?\\d{1,5}x-?\\d{1,5}") ||
        (rate != NULL && !JSON_NODE_HOLDS_NULL(rate) &&
         !like(nema_json_string(entry, "rate"), "\\d{1,4}(\\.\\d{1,3})?")) ||
        rotate == NULL || !g_strv_contains(turns, rotate) || !boolean(entry, "primary", &primary))
        return NULL;
    return entry;
}

static void add(GPtrArray *args, const char *value)
{
    g_ptr_array_add(args, g_strdup(value));
}

static void position(JsonObject *entry, int *x, int *y)
{
    const char *pos = nema_json_string(entry, "pos");

    *x = (int)g_ascii_strtoll(pos, NULL, 10);
    *y = (int)g_ascii_strtoll(strchr(pos, 'x') + 1, NULL, 10);
}

GPtrArray *nema_restore_args(GPtrArray *outputs, JsonObject *saved)
{
    GPtrArray *args = g_ptr_array_new_with_free_func(g_free);
    g_autoptr(GList) names = json_object_get_members(saved);
    int left = G_MAXINT, top = G_MAXINT, lit = 0;

    if (json_object_get_size(saved) != outputs->len)
        return args;
    for (GList *l = names; l != NULL; l = l->next) {
        JsonObject *entry;
        gboolean active = FALSE;

        if (find(outputs, l->data) < 0 || (entry = valid_entry(saved, l->data)) == NULL)
            return args;
        (void)boolean(entry, "active", &active);
        if (active) {
            int x, y;

            position(entry, &x, &y);
            left = MIN(left, x);
            top = MIN(top, y);
        }
    }
    for (GList *l = names; l != NULL; l = l->next) {
        const NemaOutput *now = g_ptr_array_index(outputs, (guint)find(outputs, l->data));
        JsonObject *want = valid_entry(saved, l->data);
        gboolean active = FALSE, primary = FALSE;
        const char *mode, *rate;
        char pos[32];
        int x, y;

        add(args, "--output");
        add(args, l->data);
        (void)boolean(want, "active", &active);
        if (!active) {
            add(args, "--off");
            continue;
        }
        mode = nema_json_string(want, "mode");
        if (!g_ptr_array_find_with_equal_func(now->modes, mode, g_str_equal, NULL)) {
            g_ptr_array_set_size(args, 0);
            return args;
        }
        lit++;
        add(args, "--mode");
        add(args, mode);
        rate = nema_json_string(want, "rate");
        if (rate != NULL) {
            add(args, "--rate");
            add(args, rate);
        }
        position(want, &x, &y);
        g_snprintf(pos, sizeof pos, "%dx%d", x - left, y - top);
        add(args, "--pos");
        add(args, pos);
        add(args, "--rotate");
        add(args, nema_json_string(want, "rotate"));
        (void)boolean(want, "primary", &primary);
        if (primary)
            add(args, "--primary");
    }
    if (lit == 0)
        g_ptr_array_set_size(args, 0);
    return args;
}
