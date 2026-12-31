/* The Nema Start window and application (GTK 3). */
#define _GNU_SOURCE
#include "app.h"
#include "core.h"
#include "sys.h"
#include <gio/gdesktopappinfo.h>
#include <glib-unix.h>
#include <gtk/gtk.h>
#include <stdio.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#define WIDTH 560
#define HEIGHT 640

static const char CSS[] =
    "window.nema-start { background-color: #1d2a39; color: #F4F7FA;"
    "  border: 1px solid rgba(88,194,178,0.55); }"
    "window.nema-start.rounded { border-radius: 12px; }"
    ".nema-start .title { font-weight: bold; font-size: 14px; color: #F4F7FA; }"
    ".nema-start .user { color: #9FB0BF; }"
    ".nema-start entry { background-color: #233448; color: #F4F7FA; caret-color: #58C2B2;"
    "  border: 1px solid #2f465f; border-radius: 8px; padding: 8px 10px; min-height: 22px; }"
    ".nema-start entry:focus { border-color: #58C2B2; }"
    ".nema-start list, .nema-start scrolledwindow, .nema-start viewport { background-color: transparent; }"
    ".nema-start treeview, .nema-start treeview.view { background-color: transparent; color: #F4F7FA; }"
    ".nema-start treeview:selected, .nema-start treeview.view:selected {"
    "  background-color: #58C2B2; color: #0F1B27; }"
    ".nema-start .sidebar row { padding: 8px 12px; border-radius: 8px; color: #F4F7FA; }"
    ".nema-start .sidebar row:hover { background-color: #2a3f56; }"
    ".nema-start .sidebar row:selected { background-color: #58C2B2; color: #0F1B27; }"
    ".nema-start .sidebar row:selected label { color: #0F1B27; }"
    ".nema-start separator { background-color: #2f465f; min-width: 1px; min-height: 1px; }"
    ".nema-start button.power { background: transparent; border: none; box-shadow: none;"
    "  border-radius: 8px; padding: 6px 10px; color: #F4F7FA; }"
    ".nema-start button.power:hover { background-color: #2a3f56; }"
    ".nema-start button.danger:hover { background-color: #6a2f3b; }";

/* ---- English and Arabic texts ---- */
static const struct { const char *key, *en, *ar; } TEXT[] = {
    { "title", "Nema Start", "Nema Start" },
    { "search", "Search apps, or type a command or a sum", "ابحث في التطبيقات، أو اكتب أمراً أو عملية حسابية" },
    { "fav", "Favorites", "المفضلة" },
    { "recent", "Recent", "الأخيرة" },
    { "all", "All apps", "كل التطبيقات" },
    { "Multimedia", "Multimedia", "الوسائط" },
    { "Development", "Development", "البرمجة" },
    { "Education", "Education", "التعليم" },
    { "Games", "Games", "الألعاب" },
    { "Graphics", "Graphics", "الرسوميات" },
    { "Internet", "Internet", "الإنترنت" },
    { "Office", "Office", "المكتب" },
    { "Science", "Science", "العلوم" },
    { "Settings", "Settings", "الإعدادات" },
    { "System", "System", "النظام" },
    { "Utilities", "Utilities", "الأدوات" },
    { "Other", "Other", "أخرى" },
    { "no_fav", "No favorites yet\nRight-click an app to add it",
                "لا توجد مفضلة بعد\nاضغط بزر الفأرة الأيمن على تطبيق لإضافته" },
    { "no_recent", "Nothing here yet\nApps you open will appear here",
                   "لا شيء هنا بعد\nالتطبيقات التي تفتحها ستظهر هنا" },
    { "run", "Run: ", "تشغيل: " },
    { "copy", "Press Enter to copy the result", "اضغط Enter لنسخ النتيجة" },
    { "admin", "Run as administrator", "تشغيل كمسؤول" },
    { "add_fav", "Add to favorites", "إضافة إلى المفضلة" },
    { "del_fav", "Remove from favorites", "إزالة من المفضلة" },
    { "lock", "Lock", "قفل الشاشة" },
    { "logout", "Log out", "تسجيل الخروج" },
    { "suspend", "Suspend", "سكون" },
    { "reboot", "Restart", "إعادة التشغيل" },
    { "poweroff", "Shut down", "إيقاف التشغيل" },
    { "cancel", "Cancel", "إلغاء" },
    { "power_failed", "Could not run: %s", "تعذّر التنفيذ: %s" },
};
static gboolean arabic;

static const char *tr(const char *key)
{
    for (gsize i = 0; i < G_N_ELEMENTS(TEXT); i++)
        if (!strcmp(TEXT[i].key, key))
            return arabic ? TEXT[i].ar : TEXT[i].en;
    return key;
}

/* one line of the list: no widget is created per application */
typedef enum { ROW_APP, ROW_CALC, ROW_RUN, ROW_HINT } RowKind;
typedef struct {
    RowKind kind;
    StartItem *item;
    GAppInfo *app;
    char *name, *title, *subtitle, *value; /* value: calculator result or command */
    GIcon *icon;
} Row;

static struct {
    GtkApplication *app;
    GtkWidget *win, *search, *sidebar, *view, *scroller;
    GtkListStore *store;
    StartState *state;
    GPtrArray *apps;       /* Row*, all installed applications */
    GHashTable *by_id;     /* id -> Row* */
    GHashTable *favorites; /* set of ids */
    Row calc_row, run_row, hint_row;
    GIcon *fallback;
    GAppInfoMonitor *monitor;
    char cat[32];
    const char *cmd;
    gboolean menu_open, resident, querying;
    guint reload_id;
    int jobs, server;
} S;

static void refresh(void);
static void hide_menu(void);

static void row_free(gpointer data)
{
    Row *r = data;

    start_item_free(r->item);
    g_clear_object(&r->app);
    g_clear_object(&r->icon);
    g_free(r->name); g_free(r->title); g_free(r->subtitle); g_free(r->value);
    g_free(r);
}

/* leave at once; GTK's own shutdown can take over a second */
static void fast_exit(void)
{
    ipc_remove_runtime_files();
    fflush(NULL);
    _exit(0);
}

static void job_started(void) { S.jobs++; }

static void job_finished(void)
{
    S.jobs = MAX(0, S.jobs - 1);
    if (!S.jobs && !S.resident && S.win && !gtk_widget_get_visible(S.win))
        fast_exit();
}

static void notify(const char *title, const char *body)
{
    const char *argv[] = { "notify-send", "-a", "Nema", title, body, NULL };

    start_log("%s: %s", title, body);
    if (!g_spawn_async(NULL, (char **)argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL))
        fprintf(stderr, "%s: %s\n", title, body);
}

static void new_session(gpointer data) { (void)data; setsid(); }

static void spawn_detached(char **argv)
{
    g_autoptr(GError) error = NULL;

    if (!g_spawn_async(NULL, argv, NULL,
                       G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                       new_session, NULL, NULL, &error))
        notify("Nema Start", error->message);
}

/* ---- the list ---- */
static Row *row_at(GtkTreeModel *model, GtkTreeIter *it)
{
    Row *row = NULL;
    gtk_tree_model_get(model, it, 0, &row, -1);
    return row;
}

static Row *row_at_path(GtkTreePath *path)
{
    GtkTreeIter it;
    return gtk_tree_model_get_iter(GTK_TREE_MODEL(S.store), &it, path) ? row_at(GTK_TREE_MODEL(S.store), &it) : NULL;
}

static void icon_data(GtkTreeViewColumn *col, GtkCellRenderer *cell, GtkTreeModel *model, GtkTreeIter *it, gpointer d)
{
    Row *row = row_at(model, it);
    (void)col; (void)d;
    g_object_set(cell, "gicon", row->icon ? row->icon : S.fallback, "visible", row->kind != ROW_HINT, NULL);
}

static void text_data(GtkTreeViewColumn *col, GtkCellRenderer *cell, GtkTreeModel *model, GtkTreeIter *it, gpointer d)
{
    Row *row = row_at(model, it);
    const char *title = row->title ? row->title : "";
    (void)col; (void)d;
    g_autofree char *markup = row->subtitle && *row->subtitle
        ? g_markup_printf_escaped("%s\n<span size=\"small\" alpha=\"65%%\">%s</span>", title, row->subtitle)
        : g_markup_escape_text(title, -1);
    g_object_set(cell, "markup", markup, NULL);
}

static void star_data(GtkTreeViewColumn *col, GtkCellRenderer *cell, GtkTreeModel *model, GtkTreeIter *it, gpointer d)
{
    Row *row = row_at(model, it);
    (void)col; (void)d;
    g_object_set(cell, "text",
                 row->kind == ROW_APP && g_hash_table_contains(S.favorites, row->item->id) ? "★" : "", NULL);
}

static gboolean can_select(GtkTreeSelection *sel, GtkTreeModel *model, GtkTreePath *path, gboolean cur, gpointer d)
{
    GtkTreeIter it;
    (void)sel; (void)cur; (void)d;
    if (!gtk_tree_model_get_iter(model, &it, path)) return TRUE;
    Row *row = row_at(model, &it);
    return !row || row->kind != ROW_HINT;
}

/* ---- applications ---- */
static int by_name(gconstpointer a, gconstpointer b)
{
    return strcmp((*(Row *const *)a)->item->name_n, (*(Row *const *)b)->item->name_n);
}

/* (re)read the installed applications from the .desktop files */
static void populate(void)
{
    GList *all = g_app_info_get_all();

    gtk_list_store_clear(S.store); /* it points into the old rows */
    g_hash_table_remove_all(S.by_id);
    g_ptr_array_set_size(S.apps, 0);
    for (GList *l = all; l; l = l->next) {
        GAppInfo *app = l->data;
        const char *name = g_app_info_get_display_name(app);
        const char *const *keywords = NULL;
        const char *generic = NULL, *categories = NULL;

        if (!g_app_info_should_show(app) || !name || !*name) continue;
        if (G_IS_DESKTOP_APP_INFO(app)) {
            GDesktopAppInfo *d = G_DESKTOP_APP_INFO(app);
            keywords = g_desktop_app_info_get_keywords(d);
            generic = g_desktop_app_info_get_generic_name(d);
            categories = g_desktop_app_info_get_categories(d);
        }
        Row *row = g_new0(Row, 1);
        row->kind = ROW_APP;
        row->app = g_object_ref(app);
        row->item = start_item_new(g_app_info_get_id(app), name, generic, g_app_info_get_description(app),
                                   keywords, g_app_info_get_executable(app), categories);
        row->title = g_strdup(name);
        row->subtitle = g_strdup(g_app_info_get_description(app));
        row->icon = g_app_info_get_icon(app) ? g_object_ref(g_app_info_get_icon(app)) : NULL;
        g_ptr_array_add(S.apps, row);
    }
    g_list_free_full(all, g_object_unref);
    g_ptr_array_sort(S.apps, by_name);
    for (guint i = 0; i < S.apps->len; i++) {
        Row *row = S.apps->pdata[i];
        g_hash_table_replace(S.by_id, row->item->id, row);
    }
}

static void read_favorites(void)
{
    g_hash_table_remove_all(S.favorites);
    for (guint i = 0; S.state->favorites && i < S.state->favorites->len; i++)
        g_hash_table_add(S.favorites, g_strdup(S.state->favorites->pdata[i]));
}

static void resolve_favorites(void)
{
    if (!S.state->favorites) {
        GPtrArray *ids = g_ptr_array_new();
        for (guint i = 0; i < S.apps->len; i++)
            g_ptr_array_add(ids, ((Row *)S.apps->pdata[i])->item->id);
        g_ptr_array_add(ids, NULL);
        S.state->favorites = start_default_favorites((const char *const *)ids->pdata);
        start_state_save(S.state);
        g_ptr_array_free(ids, TRUE);
    }
    read_favorites();
}

static GtkWidget *sidebar_row(const char *key)
{
    GList *children = gtk_container_get_children(GTK_CONTAINER(S.sidebar));
    GtkWidget *found = NULL;

    for (GList *l = children; l; l = l->next)
        if (!g_strcmp0(g_object_get_data(l->data, "key"), key))
            found = l->data;
    g_list_free(children);
    return found;
}

static void build_sidebar(const char *keep)
{
    static const char *const ORDER[] = { "Settings", "Multimedia", "Development", "Education", "Games",
                                         "Graphics", "Internet", "Office", "Science", "System", "Utilities", "Other" };
    g_autofree char *wanted = g_strdup(keep);
    const char *keys[3 + G_N_ELEMENTS(ORDER)] = { "fav", "recent", "all" };
    gsize n = 3;
    GList *children = gtk_container_get_children(GTK_CONTAINER(S.sidebar));

    for (GList *l = children; l; l = l->next)
        gtk_widget_destroy(l->data);
    g_list_free(children);
    for (gsize c = 0; c < G_N_ELEMENTS(ORDER); c++)
        for (guint i = 0; i < S.apps->len; i++)
            if (!strcmp(((Row *)S.apps->pdata[i])->item->category, ORDER[c])) {
                keys[n++] = ORDER[c];
                break;
            }
    for (gsize i = 0; i < n; i++) {
        GtkWidget *row = gtk_list_box_row_new();
        GtkWidget *label = gtk_label_new(tr(keys[i]));
        gtk_label_set_xalign(GTK_LABEL(label), 0);
        g_object_set_data(G_OBJECT(row), "key", (gpointer)keys[i]); /* static strings */
        gtk_container_add(GTK_CONTAINER(row), label);
        gtk_widget_show_all(row);
        gtk_container_add(GTK_CONTAINER(S.sidebar), row);
    }
    if (wanted && sidebar_row(wanted)) g_strlcpy(S.cat, wanted, sizeof S.cat);
    else g_strlcpy(S.cat, g_hash_table_size(S.favorites) ? "fav" : "all", sizeof S.cat);
    gtk_list_box_select_row(GTK_LIST_BOX(S.sidebar), GTK_LIST_BOX_ROW(sidebar_row(S.cat)));
}

/* ---- filtering ---- */
static void select_index(int index)
{
    int count = gtk_tree_model_iter_n_children(GTK_TREE_MODEL(S.store), NULL);

    if (!count) return;
    index = CLAMP(index, 0, count - 1);
    GtkTreePath *path = gtk_tree_path_new_from_indices(index, -1);
    Row *row = row_at_path(path);
    if (row && row->kind != ROW_HINT) {
        gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(S.view)), path);
        gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(S.view), path, NULL, FALSE, 0, 0);
    }
    gtk_tree_path_free(path);
}

static int selected_index(void)
{
    GtkTreeModel *model;
    GtkTreeIter it;

    if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(S.view)), &model, &it))
        return -1;
    GtkTreePath *path = gtk_tree_model_get_path(model, &it);
    int index = gtk_tree_path_get_indices(path)[0];
    gtk_tree_path_free(path);
    return index;
}

static void append(Row *row)
{
    gtk_list_store_insert_with_values(S.store, NULL, -1, 0, row, -1);
}

typedef struct { int score; Row *row; } Scored;

static int best_first(gconstpointer a, gconstpointer b)
{
    const Scored *x = a, *y = b;
    return x->score != y->score ? y->score - x->score : strcmp(x->row->item->name_n, y->row->item->name_n);
}

static void refresh(void)
{
    g_autofree char *q = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(S.search))));

    S.querying = *q != '\0';
    gtk_list_store_clear(S.store);
    if (*q) {
        g_auto(GStrv) tokens = start_tokenize(q);
        GArray *scored = g_array_new(FALSE, FALSE, sizeof(Scored));
        for (guint i = 0; i < S.apps->len; i++) {
            Row *row = S.apps->pdata[i];
            int s = start_match_score(row->item, tokens);
            if (!s) continue;
            const StartUsage *u = g_hash_table_lookup(S.state->usage, row->item->id);
            Scored entry = { s + (int)MIN(u ? u->count : 0, 20) * 3, row };
            g_array_append_val(scored, entry);
        }
        g_array_sort(scored, best_first);
        g_autofree char *result = start_calculate(q);
        if (result) {
            g_free(S.calc_row.title); S.calc_row.title = g_strconcat("= ", result, NULL);
            g_free(S.calc_row.value); S.calc_row.value = g_strdup(result);
            append(&S.calc_row);
        }
        for (guint i = 0; i < scored->len && i < 100; i++)
            append(g_array_index(scored, Scored, i).row);
        g_array_unref(scored);
        g_free(S.run_row.title); S.run_row.title = g_strconcat(tr("run"), q, NULL);
        g_free(S.run_row.value); S.run_row.value = g_strdup(q);
        append(&S.run_row);
    } else {
        int shown = 0;
        if (!strcmp(S.cat, "fav")) {
            for (guint i = 0; S.state->favorites && i < S.state->favorites->len; i++) {
                Row *row = g_hash_table_lookup(S.by_id, S.state->favorites->pdata[i]);
                if (row) { append(row); shown++; }
            }
        } else if (!strcmp(S.cat, "recent")) {
            GPtrArray *ids = g_ptr_array_new();
            for (guint i = 0; i < S.apps->len; i++)
                g_ptr_array_add(ids, ((Row *)S.apps->pdata[i])->item->id);
            g_ptr_array_add(ids, NULL);
            g_autoptr(GPtrArray) recent = start_state_recent(S.state, (const char *const *)ids->pdata, 15);
            for (guint i = 0; i < recent->len; i++) {
                append(g_hash_table_lookup(S.by_id, recent->pdata[i]));
                shown++;
            }
            g_ptr_array_free(ids, TRUE);
        } else {
            for (guint i = 0; i < S.apps->len; i++) {
                Row *row = S.apps->pdata[i];
                if (!strcmp(S.cat, "all") || !strcmp(row->item->category, S.cat)) { append(row); shown++; }
            }
        }
        if (!shown && (!strcmp(S.cat, "fav") || !strcmp(S.cat, "recent"))) {
            const char *text = tr(!strcmp(S.cat, "fav") ? "no_fav" : "no_recent");
            const char *nl = strchr(text, '\n');
            g_free(S.hint_row.title); S.hint_row.title = g_strndup(text, nl ? (gsize)(nl - text) : strlen(text));
            g_free(S.hint_row.subtitle); S.hint_row.subtitle = g_strdup(nl ? nl + 1 : "");
            append(&S.hint_row);
        }
    }
    gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(S.scroller)), 0);
    select_index(0);
}

static void on_category(GtkListBox *box, GtkListBoxRow *row, gpointer d)
{
    (void)box; (void)d;
    if (!row) return;
    g_strlcpy(S.cat, g_object_get_data(G_OBJECT(row), "key"), sizeof S.cat);
    if (S.querying) gtk_entry_set_text(GTK_ENTRY(S.search), ""); /* this refreshes the list */
    else refresh();
}

static gboolean reload_apps(gpointer d)
{
    (void)d;
    S.reload_id = 0;
    populate();
    resolve_favorites();
    build_sidebar(S.cat);
    if (gtk_widget_get_visible(S.win)) refresh();
    return G_SOURCE_REMOVE;
}

static void on_apps_changed(void)
{
    if (!S.reload_id) S.reload_id = g_timeout_add(1500, reload_apps, NULL); /* debounce */
}

/* ---- actions ---- */
static void activate_row(Row *row)
{
    if (!row) return;
    if (row->kind == ROW_APP) {
        g_autoptr(GError) error = NULL;
        g_autoptr(GdkAppLaunchContext) ctx = gdk_display_get_app_launch_context(gdk_display_get_default());
        if (!g_app_info_launch(row->app, NULL, G_APP_LAUNCH_CONTEXT(ctx), &error)) {
            g_autofree char *body = g_strdup_printf("%s: %s", row->title, error->message);
            notify("Nema Start", body);
            return;
        }
        start_state_record_launch(S.state, row->item->id, -1);
        hide_menu();
    } else if (row->kind == ROW_CALC) {
        GtkClipboard *clip = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
        gtk_clipboard_set_text(clip, row->value, -1);
        gtk_clipboard_store(clip);
        hide_menu();
    } else if (row->kind == ROW_RUN) {
        g_autofree char *command = g_strdup(row->value);
        char *argv[] = { "sh", "-c", command, NULL };
        spawn_detached(argv);
        hide_menu();
    }
}

static void activate_selected(void)
{
    int index = selected_index();

    if (index < 0) return;
    GtkTreePath *path = gtk_tree_path_new_from_indices(index, -1);
    Row *row = row_at_path(path);
    gtk_tree_path_free(path);
    activate_row(row);
}

static void on_row_activated(GtkTreeView *view, GtkTreePath *path, GtkTreeViewColumn *col, gpointer d)
{
    (void)view; (void)col; (void)d;
    activate_row(row_at_path(path));
}

/* ---- input grab: catch clicks outside the window and keep the keyboard ---- */
static gboolean grab_input(gpointer d)
{
    GdkWindow *window = gtk_widget_get_window(S.win);

    (void)d;
    if (!window || !gtk_widget_get_visible(S.win)) return G_SOURCE_REMOVE;
    GdkSeat *seat = gdk_display_get_default_seat(gdk_display_get_default());
    GdkGrabStatus status = gdk_seat_grab(seat, window, GDK_SEAT_CAPABILITY_ALL, TRUE, NULL, NULL, NULL, NULL);
    if (status != GDK_GRAB_SUCCESS) start_log("input grab failed: %d", status);
    return G_SOURCE_REMOVE;
}

static void release_input(void)
{
    gdk_seat_ungrab(gdk_display_get_default_seat(gdk_display_get_default()));
}

/* ---- power ---- */
static void power_failed(const char *action, const char *message, gpointer d)
{
    g_autofree char *flat = g_strdelimit(g_strdup(message), "\n", ' ');
    g_autofree char *title = NULL;
    const char *format = tr("power_failed");
    const char *mark = strstr(format, "%s");

    (void)d;
    start_log("power action %s failed: %s", action, flat);
    job_started(); /* before hiding, so that hiding does not end the process */
    hide_menu();
    title = g_strdup_printf("%.*s%s", (int)(mark - format), format, tr(action));
    GtkWidget *dialog = gtk_message_dialog_new(NULL, 0, GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "%s", title);
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog), "%s", message);
    gtk_window_set_title(GTK_WINDOW(dialog), tr("title"));
    gtk_window_set_keep_above(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_position(GTK_WINDOW(dialog), GTK_WIN_POS_CENTER);
    gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
    job_finished();
}

static void power_done(gpointer d) { (void)d; job_finished(); }

static gboolean confirm(const char *action)
{
    release_input();
    S.menu_open = TRUE;
    g_autofree char *question = g_strconcat(tr(action), "?", NULL);
    GtkWidget *dialog = gtk_message_dialog_new(GTK_WINDOW(S.win), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
                                               GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE, "%s", question);
    gtk_window_set_title(GTK_WINDOW(dialog), tr("title"));
    gtk_window_set_keep_above(GTK_WINDOW(dialog), TRUE);
    gtk_dialog_add_button(GTK_DIALOG(dialog), tr("cancel"), GTK_RESPONSE_CANCEL);
    gtk_dialog_add_button(GTK_DIALOG(dialog), tr(action), GTK_RESPONSE_YES);
    gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_CANCEL);
    int answer = gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
    S.menu_open = FALSE;
    if (answer != GTK_RESPONSE_YES) {
        grab_input(NULL);
        return FALSE;
    }
    return TRUE;
}

static void on_power(GtkButton *button, gpointer action)
{
    GPtrArray *commands = power_plan(action);

    (void)button;
    if (!commands->len) {
        g_ptr_array_unref(commands);
        power_failed(action, power_missing_message(action), NULL);
        return;
    }
    if (power_needs_confirm(action) && !confirm(action)) {
        g_ptr_array_unref(commands);
        return;
    }
    job_started(); /* before hiding, so that hiding does not end the process */
    hide_menu();
    power_job_start(action, commands, POWER_GRACE_MS, power_failed, power_done, NULL);
}

/* ---- context menu ---- */
static void on_toggle_favorite(GtkMenuItem *item, gpointer d)
{
    (void)d;
    start_state_toggle_favorite(S.state, g_object_get_data(G_OBJECT(item), "value"));
    read_favorites();
    if (!strcmp(S.cat, "fav") && !S.querying) refresh();
    else gtk_widget_queue_draw(S.view);
}

/* run with administrator rights (nema-admin asks polkit for the password) */
static void on_admin(GtkMenuItem *item, gpointer d)
{
    g_autofree char *filename = g_strdup(g_object_get_data(G_OBJECT(item), "value"));
    char *argv[] = { "nema-admin", "app", filename, NULL };

    (void)d;
    hide_menu();
    spawn_detached(argv);
}

static gboolean menu_closed(gpointer menu)
{
    S.menu_open = FALSE;
    if (gtk_widget_get_visible(S.win)) grab_input(NULL);
    gtk_widget_destroy(menu);
    return G_SOURCE_REMOVE;
}

static void on_menu_hide(GtkWidget *menu, gpointer d)
{
    (void)d;
    g_timeout_add(200, menu_closed, menu);
}

static void menu_item(GtkWidget *menu, const char *label, const char *value, GCallback activate)
{
    GtkWidget *item = gtk_menu_item_new_with_label(label);

    g_object_set_data_full(G_OBJECT(item), "value", g_strdup(value), g_free);
    g_signal_connect(item, "activate", activate, NULL);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
}

static gboolean on_list_click(GtkWidget *view, GdkEventButton *event, gpointer d)
{
    GtkTreePath *path = NULL;

    (void)d;
    if (event->button != 3
        || !gtk_tree_view_get_path_at_pos(GTK_TREE_VIEW(view), (int)event->x, (int)event->y, &path, NULL, NULL, NULL))
        return FALSE;
    Row *row = row_at_path(path);
    if (!row || row->kind != ROW_APP) {
        gtk_tree_path_free(path);
        return FALSE;
    }
    gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(view)), path);
    gtk_tree_path_free(path);

    GtkWidget *menu = gtk_menu_new();
    menu_item(menu, tr(g_hash_table_contains(S.favorites, row->item->id) ? "del_fav" : "add_fav"),
              row->item->id, G_CALLBACK(on_toggle_favorite));
    const char *filename = G_IS_DESKTOP_APP_INFO(row->app)
        ? g_desktop_app_info_get_filename(G_DESKTOP_APP_INFO(row->app)) : NULL;
    g_autofree char *admin = g_find_program_in_path("nema-admin");
    if (filename && admin)
        menu_item(menu, tr("admin"), filename, G_CALLBACK(on_admin));
    gtk_widget_show_all(menu);
    S.menu_open = TRUE;
    release_input(); /* the context menu needs the input for itself */
    g_signal_connect(menu, "hide", G_CALLBACK(on_menu_hide), NULL);
    gtk_menu_popup_at_pointer(GTK_MENU(menu), (GdkEvent *)event);
    return TRUE;
}

/* ---- window events ---- */
static gboolean on_key(GtkWidget *win, GdkEventKey *event, gpointer d)
{
    guint key = event->keyval;
    guint state = event->state & gtk_accelerator_get_default_mod_mask();

    (void)win; (void)d;
    /* the same shortcuts that open Nema Start close it again */
    if ((key == GDK_KEY_F1 && state == GDK_MOD1_MASK) || (key == GDK_KEY_Escape && state == GDK_CONTROL_MASK)) {
        hide_menu();
        return TRUE;
    }
    if (key == GDK_KEY_Escape) {
        if (*gtk_entry_get_text(GTK_ENTRY(S.search))) gtk_entry_set_text(GTK_ENTRY(S.search), "");
        else hide_menu();
        return TRUE;
    }
    if (key == GDK_KEY_Down || key == GDK_KEY_Up) {
        select_index(selected_index() + (key == GDK_KEY_Down ? 1 : -1));
        return TRUE;
    }
    if (key == GDK_KEY_Page_Down || key == GDK_KEY_Page_Up) {
        select_index(selected_index() + (key == GDK_KEY_Page_Down ? 8 : -8));
        return TRUE;
    }
    return FALSE;
}

static gboolean on_button(GtkWidget *win, GdkEventButton *event, gpointer d)
{
    int x, y, width, height;

    (void)d;
    if (S.menu_open) return FALSE;
    gtk_window_get_position(GTK_WINDOW(win), &x, &y);
    gtk_window_get_size(GTK_WINDOW(win), &width, &height);
    if (!(x <= event->x_root && event->x_root < x + width && y <= event->y_root && event->y_root < y + height)) {
        hide_menu();
        return TRUE;
    }
    return FALSE;
}

static gboolean hide_if_inactive(gpointer d)
{
    (void)d;
    if (gtk_widget_get_visible(S.win) && !gtk_window_is_active(GTK_WINDOW(S.win)) && !S.menu_open)
        hide_menu();
    return G_SOURCE_REMOVE;
}

static void on_active(void)
{
    if (!gtk_window_is_active(GTK_WINDOW(S.win)) && gtk_widget_get_visible(S.win) && !S.menu_open)
        g_timeout_add(150, hide_if_inactive, NULL);
}

static gboolean on_delete(void) { hide_menu(); return TRUE; }

/* ---- layout ---- */
static void style(GtkWidget *w, const char *class)
{
    gtk_style_context_add_class(gtk_widget_get_style_context(w), class);
}

/* a bundled file, both when installed (<prefix>/bin) and in a source checkout (build/) */
static char *find_asset(const char *name)
{
    g_autofree char *exe = g_file_read_link("/proc/self/exe", NULL);
    if (!exe) return NULL;
    g_autofree char *dir = g_path_get_dirname(exe);
    char *path = g_build_filename(dir, "..", "share", "nema-start", name, NULL);
    if (g_file_test(path, G_FILE_TEST_EXISTS)) return path;
    g_free(path);
    path = g_build_filename(dir, "..", "assets", name, NULL);
    if (g_file_test(path, G_FILE_TEST_EXISTS)) return path;
    g_free(path);
    return NULL;
}

static void build_ui(void)
{
    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_container_set_border_width(GTK_CONTAINER(root), 14);
    gtk_container_add(GTK_CONTAINER(S.win), root);

    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    g_autofree char *logo = find_asset("nema-56.png");
    if (logo) {
        g_autoptr(GdkPixbuf) pix = gdk_pixbuf_new_from_file_at_size(logo, 28, 28, NULL);
        if (pix) gtk_box_pack_start(GTK_BOX(header), gtk_image_new_from_pixbuf(pix), FALSE, FALSE, 0);
    }
    GtkWidget *title = gtk_label_new(tr("title"));
    gtk_label_set_xalign(GTK_LABEL(title), 0);
    style(title, "title");
    gtk_box_pack_start(GTK_BOX(header), title, TRUE, TRUE, 0);
    const char *real = g_get_real_name();
    GtkWidget *user = gtk_label_new(!*real || !strcmp(real, "Unknown") ? g_get_user_name() : real);
    style(user, "user");
    gtk_box_pack_end(GTK_BOX(header), user, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(root), header, FALSE, FALSE, 0);

    S.search = gtk_search_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(S.search), tr("search"));
    g_signal_connect(S.search, "changed", G_CALLBACK(refresh), NULL);
    g_signal_connect(S.search, "activate", G_CALLBACK(activate_selected), NULL);
    gtk_box_pack_start(GTK_BOX(root), S.search, FALSE, FALSE, 0);

    GtkWidget *body = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    S.sidebar = gtk_list_box_new();
    style(S.sidebar, "sidebar");
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(S.sidebar), GTK_SELECTION_SINGLE);
    gtk_widget_set_size_request(S.sidebar, 150, -1);
    g_signal_connect(S.sidebar, "row-selected", G_CALLBACK(on_category), NULL);
    gtk_box_pack_start(GTK_BOX(body), S.sidebar, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(body), gtk_separator_new(GTK_ORIENTATION_VERTICAL), FALSE, FALSE, 0);

    /* a virtual list: only the rows on screen are drawn */
    S.store = gtk_list_store_new(1, G_TYPE_POINTER);
    S.view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(S.store));
    GtkTreeView *view = GTK_TREE_VIEW(S.view);
    gtk_tree_view_set_headers_visible(view, FALSE);
    gtk_tree_view_set_enable_search(view, FALSE);
    gtk_tree_view_set_activate_on_single_click(view, TRUE);
    gtk_tree_view_set_show_expanders(view, FALSE);
    GtkTreeViewColumn *column = gtk_tree_view_column_new();
    gtk_tree_view_column_set_sizing(column, GTK_TREE_VIEW_COLUMN_FIXED);
    gtk_tree_view_column_set_expand(column, TRUE);
    GtkCellRenderer *icon = gtk_cell_renderer_pixbuf_new();
    g_object_set(icon, "stock-size", GTK_ICON_SIZE_DND, NULL);
    gtk_cell_renderer_set_padding(icon, 6, 6);
    gtk_tree_view_column_pack_start(column, icon, FALSE);
    gtk_tree_view_column_set_cell_data_func(column, icon, icon_data, NULL, NULL);
    GtkCellRenderer *text = gtk_cell_renderer_text_new();
    g_object_set(text, "ellipsize", PANGO_ELLIPSIZE_END, NULL);
    gtk_tree_view_column_pack_start(column, text, TRUE);
    gtk_tree_view_column_set_cell_data_func(column, text, text_data, NULL, NULL);
    GtkCellRenderer *star = gtk_cell_renderer_text_new();
    gtk_cell_renderer_set_padding(star, 8, 0);
    gtk_tree_view_column_pack_start(column, star, FALSE);
    gtk_tree_view_column_set_cell_data_func(column, star, star_data, NULL, NULL);
    gtk_tree_view_append_column(view, column);
    gtk_tree_view_set_fixed_height_mode(view, TRUE);
    GtkTreeSelection *selection = gtk_tree_view_get_selection(view);
    gtk_tree_selection_set_mode(selection, GTK_SELECTION_SINGLE);
    gtk_tree_selection_set_select_function(selection, can_select, NULL, NULL);
    g_signal_connect(view, "row-activated", G_CALLBACK(on_row_activated), NULL);
    g_signal_connect(view, "button-press-event", G_CALLBACK(on_list_click), NULL);

    S.scroller = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(S.scroller), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(S.scroller), S.view);
    gtk_box_pack_start(GTK_BOX(body), S.scroller, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(root), body, TRUE, TRUE, 0);

    static const struct { const char *action, *icon; gboolean danger; } BUTTONS[] = {
        { "lock", "system-lock-screen-symbolic", FALSE }, { "suspend", "system-suspend-symbolic", FALSE },
        { "logout", "system-log-out-symbolic", FALSE }, { "reboot", "system-reboot-symbolic", TRUE },
        { "poweroff", "system-shutdown-symbolic", TRUE },
    };
    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    GtkIconTheme *theme = gtk_icon_theme_get_default();
    for (gsize i = 0; i < G_N_ELEMENTS(BUTTONS); i++) {
        GtkWidget *button = gtk_icon_theme_has_icon(theme, BUTTONS[i].icon)
            ? gtk_button_new_from_icon_name(BUTTONS[i].icon, GTK_ICON_SIZE_LARGE_TOOLBAR)
            : gtk_button_new_with_label(tr(BUTTONS[i].action));
        gtk_widget_set_tooltip_text(button, tr(BUTTONS[i].action));
        gtk_button_set_relief(GTK_BUTTON(button), GTK_RELIEF_NONE);
        style(button, "power");
        if (BUTTONS[i].danger) style(button, "danger");
        g_signal_connect(button, "clicked", G_CALLBACK(on_power), (gpointer)BUTTONS[i].action);
        gtk_box_pack_start(GTK_BOX(bar), button, FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(root), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(root), bar, FALSE, FALSE, 0);
}

static void create_window(void)
{
    S.win = gtk_application_window_new(S.app);
    GtkWindow *win = GTK_WINDOW(S.win);
    gtk_window_set_title(win, tr("title"));
    S.state = start_state_new(NULL);
    g_strlcpy(S.cat, "fav", sizeof S.cat);
    S.apps = g_ptr_array_new_with_free_func(row_free);
    S.by_id = g_hash_table_new(g_str_hash, g_str_equal);
    S.favorites = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    gtk_window_set_decorated(win, FALSE);
    gtk_window_set_resizable(win, FALSE);
    gtk_window_set_skip_taskbar_hint(win, TRUE);
    gtk_window_set_skip_pager_hint(win, TRUE);
    gtk_window_set_keep_above(win, TRUE);
    gtk_window_set_role(win, "nema-start");
    style(S.win, "nema-start");
    GdkScreen *screen = gtk_widget_get_screen(S.win);
    GdkVisual *visual = gdk_screen_get_rgba_visual(screen);
    if (visual && gdk_screen_is_composited(screen)) {
        gtk_widget_set_visual(S.win, visual);
        style(S.win, "rounded");
    }

    S.calc_row.kind = ROW_CALC;
    S.calc_row.subtitle = g_strdup(tr("copy"));
    S.calc_row.icon = g_themed_icon_new("accessories-calculator");
    S.run_row.kind = ROW_RUN;
    S.run_row.icon = g_themed_icon_new("system-run");
    S.hint_row.kind = ROW_HINT;
    build_ui();
    populate();
    resolve_favorites();
    build_sidebar(NULL);
    gtk_widget_add_events(S.win, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(S.win, "button-press-event", G_CALLBACK(on_button), NULL);
    g_signal_connect(S.win, "key-press-event", G_CALLBACK(on_key), NULL);
    g_signal_connect(S.win, "notify::is-active", G_CALLBACK(on_active), NULL);
    g_signal_connect(S.win, "delete-event", G_CALLBACK(on_delete), NULL);
    /* applications can be installed or removed while Nema Start stays in memory */
    S.monitor = g_app_info_monitor_get();
    g_signal_connect(S.monitor, "changed", G_CALLBACK(on_apps_changed), NULL);
}

/* ---- show / hide ---- */
static void place(void)
{
    GdkDisplay *display = gdk_display_get_default();
    GdkRectangle area, geo;
    int x = 0, y = 0;

    gdk_device_get_position(gdk_seat_get_pointer(gdk_display_get_default_seat(display)), NULL, &x, &y);
    GdkMonitor *mon = gdk_display_get_monitor_at_point(display, x, y);
    if (!mon) mon = gdk_display_get_primary_monitor(display);
    if (!mon) mon = gdk_display_get_monitor(display, 0);
    if (!mon) return;
    gdk_monitor_get_workarea(mon, &area);
    gdk_monitor_get_geometry(mon, &geo);
    int width = MAX(320, MIN(WIDTH, area.width - 16));
    int height = MAX(320, MIN(HEIGHT, area.height - 16));
    gtk_widget_set_size_request(S.win, width, height);
    gtk_window_resize(GTK_WINDOW(S.win), width, height);
    /* taskbar at the top, or (the default) at the bottom */
    gtk_window_move(GTK_WINDOW(S.win), area.x + 8, area.y > geo.y ? area.y + 8 : area.y + area.height - height - 8);
}

static void show_menu(void)
{
    gtk_entry_set_text(GTK_ENTRY(S.search), "");
    g_strlcpy(S.cat, g_hash_table_size(S.favorites) ? "fav" : "all", sizeof S.cat);
    GtkWidget *row = sidebar_row(S.cat);
    if (row) gtk_list_box_select_row(GTK_LIST_BOX(S.sidebar), GTK_LIST_BOX_ROW(row));
    refresh();
    place();
    gtk_widget_show_all(S.win);
    gtk_window_present(GTK_WINDOW(S.win));
    GdkWindow *window = gtk_widget_get_window(S.win);
    if (window) gdk_window_focus(window, GDK_CURRENT_TIME);
    gtk_widget_grab_focus(S.search);
    g_timeout_add(60, grab_input, NULL);
}

static void hide_menu(void)
{
    release_input();
    gtk_widget_hide(S.win);
    if (!S.resident && !S.jobs) fast_exit();
}

/* ---- application ---- */
static void dispatch(const char *cmd)
{
    if (!strcmp(cmd, "--quit")) fast_exit();
    if (!strcmp(cmd, "--daemon") && !S.resident) {
        S.resident = TRUE;
        g_application_hold(G_APPLICATION(S.app));
    }
    if (!S.win && strcmp(cmd, "--hide")) create_window();
    if (!S.win) {
        if (!S.resident) fast_exit();
        return;
    }
    if (!strcmp(cmd, "--daemon")) return;
    gboolean visible = gtk_widget_get_visible(S.win);
    if (!strcmp(cmd, "--show") || (!strcmp(cmd, "--toggle") && !visible)) show_menu();
    else if (visible) hide_menu();
}

static gboolean on_connection(gint fd, GIOCondition condition, gpointer d)
{
    char buffer[65] = "";
    struct timeval tv = { 0, 500000 };

    (void)condition; (void)d;
    int conn = accept4(fd, NULL, NULL, SOCK_CLOEXEC);
    if (conn < 0) return G_SOURCE_CONTINUE;
    setsockopt(conn, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(conn, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    ssize_t n = recv(conn, buffer, sizeof buffer - 1, 0);
    if (n < 0 || send(conn, "ok\n", 3, MSG_NOSIGNAL) < 0) n = 0;
    close(conn);
    buffer[MAX(n, 0)] = '\0';
    if (*g_strstrip(buffer)) dispatch(buffer);
    return G_SOURCE_CONTINUE;
}

static void on_startup(GApplication *app)
{
    GtkCssProvider *provider = gtk_css_provider_new();

    (void)app;
    /* after GTK is initialised (it resets the direction); no translation files needed */
    if (arabic) gtk_widget_set_default_direction(GTK_TEXT_DIR_RTL);
    gtk_css_provider_load_from_data(provider, CSS, -1, NULL);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(provider),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);
    S.server = ipc_listen();
    if (S.server < 0) start_log("no control socket");
    else g_unix_fd_add(S.server, G_IO_IN, on_connection, NULL);
    ipc_write_pid();
}

static void on_activate(void) { dispatch(S.cmd); }

int nema_start_ui_run(const char *cmd, int lock_fd)
{
    const char *lang = g_getenv("LC_ALL");
    char *argv[] = { "nema-start", NULL };

    (void)lock_fd; /* held for the whole life of the process */
    if (!lang || !*lang) lang = g_getenv("LC_MESSAGES");
    if (!lang || !*lang) lang = g_getenv("LANG");
    arabic = lang && g_str_has_prefix(lang, "ar");
    prctl(PR_SET_NAME, "nema-start", 0, 0, 0);
    g_set_prgname("nema-start");
    g_set_application_name("Nema Start");
    S.cmd = cmd;
    S.fallback = g_themed_icon_new("application-x-executable");
    S.app = gtk_application_new(APP_ID, G_APPLICATION_NON_UNIQUE);
    g_signal_connect(S.app, "startup", G_CALLBACK(on_startup), NULL);
    g_signal_connect(S.app, "activate", G_CALLBACK(on_activate), NULL);
    return g_application_run(G_APPLICATION(S.app), 1, argv);
}
