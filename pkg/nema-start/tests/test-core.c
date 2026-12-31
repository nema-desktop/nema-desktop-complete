#include "core.h"
#include <glib/gstdio.h>
#include <string.h>

static void calc(void)
{
    static const char *ok[][2] = { {"12*(3+4)","84"}, {"٣*٤","12"}, {"۳+۴","7"}, {"2^10","1024"}, {"10/4","2.5"},
        {"=5","5"}, {"1/3","0.3333333333"}, {"-5+2","-3"}, {"2.5*2","5"}, {"7%3","1"}, {"(2+3)*(4+5)","45"} };
    static const char *bad[] = { "7//2", "firefox", "10", "abc 1+2", "", NULL, "(1+2", "1/0", "1+", "()",
        "__import__('os')", "1;2", "2 3", "9**9**9", "2**5000", "9999999999**99" };

    for (gsize i = 0; i < G_N_ELEMENTS(ok); i++) {
        g_autofree char *r = start_calculate(ok[i][0]);
        g_assert_cmpstr(r, ==, ok[i][1]);
    }
    for (gsize i = 0; i < G_N_ELEMENTS(bad); i++)
        g_assert_null(start_calculate(bad[i]));
    g_autofree char *deep = g_strnfill(100, '(');
    g_autofree char *nines = g_strnfill(300, '9');
    g_autofree char *a = g_strconcat(deep, "1+1", NULL);
    g_autofree char *b = g_strconcat(nines, "+1", NULL);
    g_assert_null(start_calculate(a));
    g_assert_null(start_calculate(b));
}

static int score(const char *name, const char *query)
{
    static const char *kw[] = { "docx", NULL };
    StartItem *it = start_item_new("x.desktop", name, "Word Processor", "Edit letters", kw,
                                   "/usr/bin/lowriter", "");
    g_auto(GStrv) t = start_tokenize(query);
    int s = start_match_score(it, t);
    start_item_free(it);
    return s;
}

static void search(void)
{
    int exact = score("Firefox", "firefox"), prefix = score("Firefox Developer", "fire");
    int word = score("Web Firefox", "fire"), inside = score("Superfirefoxy", "fire");

    g_assert_true(exact > prefix && prefix > word && word > inside && inside > 0);
    g_assert_cmpint(score("Writer", "processor"), >, 0);
    g_assert_cmpint(score("Writer", "letters"), >, 0);
    g_assert_cmpint(score("Writer", "docx"), >, 0);
    g_assert_cmpint(score("Writer", "lowriter"), >, 0);
    g_assert_cmpint(score("Writer", "spreadsheet"), ==, 0);
    g_assert_cmpint(score("LibreOffice Calc", "libre zzz"), ==, 0);
    g_assert_cmpint(score("X", ""), ==, 0);
    g_assert_cmpint(score("المتصفح", "المُتَصَفِّح"), >, 0);
}

static void arabic(void)
{
    static const char *same[][2] = { {"أحمد","احمد"}, {"إسلام","اسلام"}, {"مستشفى","مستشفي"}, {"ـــمـتـصـفـح","متصفح"} };
    for (gsize i = 0; i < G_N_ELEMENTS(same); i++) {
        g_autofree char *a = start_norm(same[i][0]);
        g_autofree char *b = start_norm(same[i][1]);
        g_assert_cmpstr(a, ==, b);
    }
    g_auto(GStrv) t = start_tokenize("٢٠٢٤ Firefox");
    g_assert_cmpstr(t[0], ==, "2024");
    g_assert_cmpstr(t[1], ==, "firefox");
}

static void categories(void)
{
    static const char *ids[] = { "org.gnome.Foo.desktop", "nema-files.desktop", "hel-terminal.desktop", NULL };
    g_autoptr(GPtrArray) f = start_default_favorites(ids);

    g_assert_cmpstr(start_category("Network;WebBrowser;"), ==, "Internet");
    g_assert_cmpstr(start_category("Settings;System;"), ==, "Settings");
    g_assert_cmpstr(start_category(NULL), ==, "Other");
    g_assert_cmpuint(f->len, ==, 2);
    g_assert_cmpstr(f->pdata[0], ==, "hel-terminal.desktop");
}

static void state(void)
{
    g_autofree char *dir = g_dir_make_tmp("start-XXXXXX", NULL);
    g_autofree char *path = g_build_filename(dir, "sub", "start.json", NULL);
    StartState *s = start_state_new(path);

    g_assert_null(s->favorites);
    g_assert_true(start_state_toggle_favorite(s, "a \"q\" ب.desktop"));
    start_state_record_launch(s, "a.desktop", 100);
    start_state_record_launch(s, "b.desktop", 300);
    start_state_record_launch(s, "a.desktop", 200);
    start_state_free(s);
    s = start_state_new(path);
    g_assert_cmpstr(s->favorites->pdata[0], ==, "a \"q\" ب.desktop");
    g_assert_cmpint(((StartUsage *)g_hash_table_lookup(s->usage, "a.desktop"))->count, ==, 2);
    const char *valid[] = { "a.desktop", "b.desktop", NULL };
    g_autoptr(GPtrArray) r = start_state_recent(s, valid, 15);
    g_assert_cmpstr(r->pdata[0], ==, "b.desktop");
    for (int i = 0; i < MAX_USAGE + 5; i++) {
        g_autofree char *id = g_strdup_printf("bulk%d", i);
        StartUsage *u = g_new0(StartUsage, 1);
        g_hash_table_replace(s->usage, g_strdup(id), u);
    }
    start_state_record_launch(s, "new.desktop", 1000000000);
    g_assert_cmpuint(g_hash_table_size(s->usage), <=, MAX_USAGE);
    g_assert_true(g_hash_table_contains(s->usage, "new.desktop"));
    start_state_free(s);

    static const char *corrupt[] = { "", "{not json", "[]", "null", "{\"favorites\": 5, \"usage\": []}",
        "{\"favorites\": [1, null, \"ok.desktop\"], \"usage\": {\"a\": 3, \"b\": {\"count\": \"x\"}}}" };
    for (gsize i = 0; i < G_N_ELEMENTS(corrupt); i++) {
        g_assert_true(g_file_set_contents(path, corrupt[i], -1, NULL));
        s = start_state_new(path);
        if (i == 5) {
            g_assert_cmpstr(s->favorites->pdata[0], ==, "ok.desktop");
            g_assert_cmpuint(g_hash_table_size(s->usage), ==, 0);
        }
        start_state_free(s);
    }
    g_unlink(path);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/calc", calc);
    g_test_add_func("/search", search);
    g_test_add_func("/arabic", arabic);
    g_test_add_func("/categories", categories);
    g_test_add_func("/state", state);
    return g_test_run();
}
