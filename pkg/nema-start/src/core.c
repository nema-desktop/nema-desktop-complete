#include "core.h"
#include "json.h"
#include <math.h>
#include <string.h>

/* ---- text ---- */
static char *digits(const char *text)
{
    GString *out = g_string_new(NULL);

    for (const char *p = text ? text : ""; *p; p = g_utf8_next_char(p)) {
        gunichar c = g_utf8_get_char(p);
        if (c >= 0x660 && c <= 0x669) c = '0' + (c - 0x660);
        else if (c >= 0x6F0 && c <= 0x6F9) c = '0' + (c - 0x6F0);
        g_string_append_unichar(out, c);
    }
    return g_string_free(out, FALSE);
}

/* casefold, and make Arabic search tolerant (diacritics, tatweel, alef forms) */
char *start_norm(const char *text)
{
    GString *out = g_string_new(NULL);
    char *result;

    for (const char *p = text ? text : ""; *p; p = g_utf8_next_char(p)) {
        gunichar c = g_utf8_get_char(p);
        if (c == 0x640 || (c >= 0x64B && c < 0x660)) continue;
        if (c == 0x623 || c == 0x625 || c == 0x622 || c == 0x671) c = 0x627;
        else if (c == 0x649) c = 0x64A;
        g_string_append_unichar(out, c);
    }
    result = g_utf8_casefold(out->str, -1);
    g_string_free(out, TRUE);
    return result;
}

static char **split_words(const char *text)
{
    GPtrArray *a = g_ptr_array_new();
    const char *start = NULL, *p = text;

    for (;; p = g_utf8_next_char(p)) {
        gboolean end = !*p || g_unichar_isspace(g_utf8_get_char(p));
        if (!end && !start) start = p;
        if (end && start) { g_ptr_array_add(a, g_strndup(start, p - start)); start = NULL; }
        if (!*p) break;
    }
    g_ptr_array_add(a, NULL);
    return (char **)g_ptr_array_free(a, FALSE);
}

char **start_tokenize(const char *query)
{
    g_autofree char *d = digits(query);
    g_autofree char *n = start_norm(d);
    return split_words(n);
}

/* ---- calculator: the same precedence as before (** binds tighter than a leading minus) ---- */
typedef struct { double v; gboolean real; } Num;
typedef struct { const char *p; int depth; gboolean bad; } Calc;

static Num sum(Calc *c);
static Num unary(Calc *c);

static void space(Calc *c) { while (g_ascii_isspace(*c->p)) c->p++; }

static Num check(Calc *c, Num n)
{
    /* whole numbers beyond 2^53 are not exact in a double: refuse them */
    if (!isfinite(n.v) || (!n.real && fabs(n.v) > 9007199254740992.0)) c->bad = TRUE;
    return n;
}

static Num atom(Calc *c)
{
    Num n = { 0, FALSE };

    space(c);
    if (*c->p == '(') {
        c->p++;
        n = sum(c);
        space(c);
        if (*c->p == ')') c->p++; else c->bad = TRUE;
        return n;
    }
    const char *s = c->p;
    int dots = 0, count = 0;
    gboolean nonzero = FALSE;
    for (; g_ascii_isdigit(*c->p) || *c->p == '.'; c->p++) {
        if (*c->p == '.') dots++;
        else { count++; nonzero |= *c->p != '0'; }
    }
    if (!count || dots > 1 || (!dots && *s == '0' && nonzero)) { c->bad = TRUE; return n; }
    n.real = dots > 0;
    n.v = g_ascii_strtod(s, NULL);
    return check(c, n);
}

static Num power(Calc *c)
{
    Num a = atom(c);

    space(c);
    if (!c->bad && (strncmp(c->p, "**", 2) == 0 || *c->p == '^')) {
        c->p += *c->p == '^' ? 1 : 2;
        Num b = unary(c);
        if (fabs(b.v) > 1000 || fabs(a.v) > 1e9 || (a.v == 0 && b.v < 0)) c->bad = TRUE;
        a.real = a.real || b.real || b.v < 0;
        a.v = pow(a.v, b.v);
        return check(c, a);
    }
    return a;
}

static Num unary(Calc *c)
{
    Num n = { 0, FALSE };

    space(c);
    if (c->bad || ++c->depth > 40) { c->bad = TRUE; return n; }
    if (*c->p == '-' || *c->p == '+') {
        char op = *c->p++;
        n = unary(c);
        if (op == '-' && (n.real || n.v != 0)) n.v = -n.v; /* whole numbers have no -0 */
    } else
        n = power(c);
    c->depth--;
    return n;
}

static Num term(Calc *c)
{
    Num a = unary(c);

    for (;;) {
        space(c);
        char op = *c->p;
        if (c->bad || (op != '*' && op != '/' && op != '%')) return a;
        gboolean floored = op == '/' && c->p[1] == '/';
        c->p += floored ? 2 : 1;
        Num b = unary(c);
        if (op != '*' && b.v == 0) { c->bad = TRUE; return a; }
        a.real = a.real || b.real || (op == '/' && !floored);
        if (op == '*') a.v *= b.v;
        else if (op == '/') a.v = floored ? floor(a.v / b.v) : a.v / b.v;
        else {
            a.v = fmod(a.v, b.v);
            if (a.v != 0 && (a.v < 0) != (b.v < 0)) a.v += b.v; /* sign of the divisor */
        }
        check(c, a);
    }
}

static Num sum(Calc *c)
{
    Num a = term(c);

    for (;;) {
        space(c);
        char op = *c->p;
        if (c->bad || (op != '+' && op != '-')) return a;
        c->p++;
        Num b = term(c);
        a.real = a.real || b.real;
        a.v = op == '+' ? a.v + b.v : a.v - b.v;
        check(c, a);
    }
}

char *start_calculate(const char *query)
{
    g_autofree char *q = g_strstrip(digits(query));

    if (!*q || g_utf8_strlen(q, -1) > MAX_EXPRESSION
        || !g_regex_match_simple("\\A=?[\\d\\s().+\\-*/%^]+\\z", q, 0, 0)
        || !(*q == '=' || g_regex_match_simple("[\\d)]\\s*[-+*/%^]\\s*[\\d(.\\-+]", q, 0, 0)))
        return NULL;
    const char *p = q;
    while (*p == '=') p++;
    Calc c = { p, 0, FALSE };
    Num n = sum(&c);
    space(&c);
    if (c.bad || *c.p) return NULL;
    if (n.real) return g_strdup_printf("%.10g", n.v);
    return g_strdup_printf("%.0f", n.v + 0.0);
}

/* ---- applications ---- */
static const struct { const char *name, *members; } RULES[] = { /* first match wins */
    { "Settings", "Settings;DesktopSettings;HardwareSettings" },
    { "Multimedia", "AudioVideo;Audio;Video;Player;Recorder" },
    { "Development", "Development" }, { "Education", "Education" }, { "Games", "Game" },
    { "Graphics", "Graphics" }, { "Internet", "Network;WebBrowser;Email" },
    { "Office", "Office" }, { "Science", "Science" },
    { "System", "System;Monitor;PackageManager" }, { "Utilities", "Utility;Accessories" },
};

const char *start_category(const char *categories)
{
    g_auto(GStrv) cats = g_strsplit(categories ? categories : "", ";", -1);

    for (gsize i = 0; i < G_N_ELEMENTS(RULES); i++) {
        g_auto(GStrv) members = g_strsplit(RULES[i].members, ";", -1);
        for (int k = 0; cats[k]; k++)
            if (g_strv_contains((const char *const *)members, cats[k]))
                return RULES[i].name;
    }
    return "Other";
}

StartItem *start_item_new(const char *id, const char *name, const char *generic, const char *comment,
                          const char *const *keywords, const char *executable, const char *categories)
{
    StartItem *it = g_new0(StartItem, 1);
    GPtrArray *k = g_ptr_array_new();
    g_autofree char *base = executable && *executable ? g_path_get_basename(executable) : g_strdup("");

    it->id = g_strdup(id ? id : "");
    it->name_n = start_norm(name && *name ? name : it->id);
    g_autofree char *spaced = g_strdelimit(g_strdup(it->name_n), "-_", ' ');
    it->words = split_words(spaced);
    it->generic_n = start_norm(generic);
    it->comment_n = start_norm(comment);
    for (int i = 0; keywords && keywords[i]; i++)
        g_ptr_array_add(k, start_norm(keywords[i]));
    g_ptr_array_add(k, NULL);
    it->keywords_n = (char **)g_ptr_array_free(k, FALSE);
    it->exec_n = start_norm(base);
    it->category = start_category(categories);
    return it;
}

void start_item_free(StartItem *it)
{
    if (!it) return;
    g_free(it->id); g_free(it->name_n); g_free(it->generic_n); g_free(it->comment_n); g_free(it->exec_n);
    g_strfreev(it->words); g_strfreev(it->keywords_n);
    g_free(it);
}

static gboolean any(char **list, const char *tok, gboolean prefix)
{
    for (int i = 0; list[i]; i++)
        if (prefix ? g_str_has_prefix(list[i], tok) : strstr(list[i], tok) != NULL)
            return TRUE;
    return FALSE;
}

int start_match_score(const StartItem *it, char **tokens)
{
    int total = 0, n = 0;

    for (; tokens[n]; n++) {
        const char *t = tokens[n];
        int s = !strcmp(it->name_n, t) ? 1000 : g_str_has_prefix(it->name_n, t) ? 800
              : any(it->words, t, TRUE) ? 600 : strstr(it->name_n, t) ? 400
              : strstr(it->generic_n, t) ? 300 : any(it->keywords_n, t, FALSE) ? 250
              : strstr(it->comment_n, t) ? 150 : strstr(it->exec_n, t) ? 100 : 0;
        if (!s) return 0;
        total += s;
    }
    return n ? total / n : 0;
}

static gboolean listed(const GPtrArray *a, const char *id)
{
    return g_ptr_array_find_with_equal_func((GPtrArray *)a, id, g_str_equal, NULL);
}

GPtrArray *start_default_favorites(const char *const *ids)
{
    static const char *const WANTED[] = { "hel-terminal", "nema-files", "hel-compress", "hpi", "firefox",
                                          "chromium", "org.mozilla.firefox", "code" };
    GPtrArray *found = g_ptr_array_new_with_free_func(g_free);

    for (gsize w = 0; w < G_N_ELEMENTS(WANTED); w++)
        for (int i = 0; ids[i]; i++) {
            gsize n = strlen(ids[i]);
            if (g_str_has_suffix(ids[i], ".desktop")) n -= 8;
            g_autofree char *base = g_ascii_strdown(ids[i], n);
            if (!strcmp(base, WANTED[w]) && !listed(found, ids[i]))
                g_ptr_array_add(found, g_strdup(ids[i]));
        }
    return found;
}

/* ---- state: favorites and usage counts; a missing or corrupt file is fine ---- */
char *start_default_state_path(void)
{
    const char *base = g_getenv("XDG_STATE_HOME");

    if (base && *base) return g_build_filename(base, "nema", "start.json", NULL);
    return g_build_filename(g_get_home_dir(), ".local", "state", "nema", "start.json", NULL);
}

static void add_usage(StartState *s, const char *id, gint64 count, gint64 last)
{
    StartUsage *u = g_new(StartUsage, 1);
    u->count = count;
    u->last = last;
    g_hash_table_replace(s->usage, g_strdup(id), u);
}

static void load(StartState *s)
{
    g_autofree char *text = NULL;
    NemaJson *data;

    if (!g_file_get_contents(s->path, &text, NULL, NULL) || !g_utf8_validate(text, -1, NULL))
        return;
    data = nema_json_parse(text, NULL);
    if (data && data->type == NJ_OBJ) {
        const NemaJson *favs = nema_json_get(data, "favorites");
        const NemaJson *usage = nema_json_get(data, "usage");
        if (favs && favs->type == NJ_ARR) {
            s->favorites = g_ptr_array_new_with_free_func(g_free);
            for (guint i = 0; i < favs->items->len && s->favorites->len < MAX_FAVORITES; i++) {
                const char *f = nema_json_str(g_ptr_array_index(favs->items, i));
                if (f) g_ptr_array_add(s->favorites, g_strdup(f));
            }
        }
        for (guint i = 0; usage && usage->type == NJ_OBJ && i < usage->items->len; i++) {
            const NemaJson *v = g_ptr_array_index(usage->items, i);
            if (v->type != NJ_OBJ) continue;
            double count = nema_json_num(nema_json_get(v, "count"), NAN);
            double last = nema_json_num(nema_json_get(v, "last"), NAN);
            if (fabs(count) < 1e15 && count == floor(count) && fabs(last) < 1e15)
                add_usage(s, g_ptr_array_index(usage->keys, i), MAX(0, (gint64)count), (gint64)last);
        }
    }
    if (data) nema_json_free(data);
}

static void quote(GString *out, const char *s)
{
    g_string_append_c(out, '"');
    for (; *s; s++) {
        if (*s == '"' || *s == '\\') g_string_append_printf(out, "\\%c", *s);
        else if ((guchar)*s < 0x20) g_string_append_printf(out, "\\u%04x", (guchar)*s);
        else g_string_append_c(out, *s);
    }
    g_string_append_c(out, '"');
}

void start_state_save(const StartState *s)
{
    GString *out = g_string_new("{\"favorites\": ");
    g_autofree char *dir = g_path_get_dirname(s->path);
    g_autoptr(GError) error = NULL;
    GHashTableIter it;
    gpointer key, value;
    const char *sep = "";

    if (!s->favorites)
        g_string_append(out, "null");
    else {
        g_string_append_c(out, '[');
        for (guint i = 0; i < s->favorites->len; i++) {
            if (i) g_string_append(out, ", ");
            quote(out, g_ptr_array_index(s->favorites, i));
        }
        g_string_append_c(out, ']');
    }
    g_string_append(out, ", \"usage\": {");
    g_hash_table_iter_init(&it, s->usage);
    while (g_hash_table_iter_next(&it, &key, &value)) {
        const StartUsage *u = value;
        g_string_append(out, sep);
        quote(out, key);
        g_string_append_printf(out, ": {\"count\": %" G_GINT64_FORMAT ", \"last\": %" G_GINT64_FORMAT "}",
                               u->count, u->last);
        sep = ", ";
    }
    g_string_append(out, "}}");
    g_mkdir_with_parents(dir, 0700);
    /* writes a temporary file and renames it over the old one */
    if (!g_file_set_contents(s->path, out->str, out->len, &error))
        g_warning("could not save state: %s", error->message);
    g_string_free(out, TRUE);
}

StartState *start_state_new(const char *path)
{
    StartState *s = g_new0(StartState, 1);

    s->path = path ? g_strdup(path) : start_default_state_path();
    s->usage = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    load(s);
    return s;
}

void start_state_free(StartState *s)
{
    if (!s) return;
    g_free(s->path);
    if (s->favorites) g_ptr_array_unref(s->favorites);
    g_hash_table_unref(s->usage);
    g_free(s);
}

gboolean start_state_toggle_favorite(StartState *s, const char *id)
{
    guint at;
    gboolean now = TRUE;

    if (!s->favorites) s->favorites = g_ptr_array_new_with_free_func(g_free);
    if (g_ptr_array_find_with_equal_func(s->favorites, id, g_str_equal, &at)) {
        g_ptr_array_remove_index(s->favorites, at);
        now = FALSE;
    } else {
        g_ptr_array_add(s->favorites, g_strdup(id));
        while (s->favorites->len > MAX_FAVORITES) g_ptr_array_remove_index(s->favorites, 0);
    }
    start_state_save(s);
    return now;
}

static int newest_first(gconstpointer a, gconstpointer b, gpointer table)
{
    const StartUsage *x = g_hash_table_lookup(table, *(char *const *)a);
    const StartUsage *y = g_hash_table_lookup(table, *(char *const *)b);
    return x->last < y->last ? 1 : x->last > y->last ? -1 : 0;
}

static GPtrArray *by_age(const StartState *s)
{
    GPtrArray *ids = g_ptr_array_new_with_free_func(g_free);
    GHashTableIter it;
    gpointer key;

    g_hash_table_iter_init(&it, s->usage);
    while (g_hash_table_iter_next(&it, &key, NULL))
        g_ptr_array_add(ids, g_strdup(key));
    g_ptr_array_sort_with_data(ids, newest_first, s->usage);
    return ids;
}

void start_state_record_launch(StartState *s, const char *id, gint64 now)
{
    StartUsage *u = g_hash_table_lookup(s->usage, id);

    if (!u) {
        add_usage(s, id, 0, 0);
        u = g_hash_table_lookup(s->usage, id);
    }
    u->count++;
    u->last = now < 0 ? g_get_real_time() / G_USEC_PER_SEC : now;
    if (g_hash_table_size(s->usage) > MAX_USAGE) { /* forget the least recently used */
        g_autoptr(GPtrArray) ids = by_age(s);
        for (guint i = MAX_USAGE; i < ids->len; i++)
            g_hash_table_remove(s->usage, g_ptr_array_index(ids, i));
    }
    start_state_save(s);
}

GPtrArray *start_state_recent(const StartState *s, const char *const *valid, guint limit)
{
    g_autoptr(GPtrArray) ids = by_age(s);
    GPtrArray *out = g_ptr_array_new_with_free_func(g_free);

    for (guint i = 0; i < ids->len && out->len < limit; i++)
        if (g_strv_contains(valid, g_ptr_array_index(ids, i)))
            g_ptr_array_add(out, g_strdup(g_ptr_array_index(ids, i)));
    return out;
}
