/* The Nema Start window and application (GTK 3). */
#include "ui.h"
#include "core.h"
#include "system.h"
#include <fcntl.h>
#include <gio/gdesktopappinfo.h>
#include <glib-unix.h>
#include <glib/gstdio.h>
#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#define WIDTH 560
#define HEIGHT 640

static const char CSS[] =
    "window.nema-start { background-color: #1d2a39; color: #F4F7FA; border: 1px solid rgba(88,194,178,0.55); }"
    "window.nema-start.rounded { border-radius: 12px; }"
    ".nema-start .title { font-weight: bold; font-size: 14px; color: #F4F7FA; }"
    ".nema-start .user { color: #9FB0BF; }"
    ".nema-start entry { background-color: #233448; color: #F4F7FA; caret-color: #58C2B2;"
    "  border: 1px solid #2f465f; border-radius: 8px; padding: 8px 10px; min-height: 22px; }"
    ".nema-start entry:focus { border-color: #58C2B2; }"
    ".nema-start list, .nema-start scrolledwindow, .nema-start viewport { background-color: transparent; }"
    ".nema-start treeview, .nema-start treeview.view { background-color: transparent; color: #F4F7FA; }"
    ".nema-start treeview:selected, .nema-start treeview.view:selected { background-color: #58C2B2; color: #0F1B27; }"
    ".nema-start .sidebar row { padding: 8px 12px; border-radius: 8px; color: #F4F7FA; }"
    ".nema-start .sidebar row:hover { background-color: #2a3f56; }"
    ".nema-start .sidebar row:selected { background-color: #58C2B2; color: #0F1B27; }"
    ".nema-start .sidebar row:selected label { color: #0F1B27; }"
    ".nema-start separator { background-color: #2f465f; min-width: 1px; min-height: 1px; }"
    ".nema-start button.power { background: transparent; border: none; box-shadow: none;"
    "  border-radius: 8px; padding: 6px 10px; color: #F4F7FA; }"
    ".nema-start button.power:hover { background-color: #2a3f56; }"
    ".nema-start button.danger:hover { background-color: #6a2f3b; }";

typedef enum { ROW_APP, ROW_CALC, ROW_RUN, ROW_HINT } RowKind;
typedef struct {
    RowKind kind;
    StartItem *item;  /* apps only */
    GAppInfo *app;
    char *title, *subtitle, *value; /* value: the result or the command */
    GIcon *icon;
} Row;

static struct {
    GtkApplication *app;
    GtkWidget *win, *search, *sidebar, *view, *scroller, *menu;
    GtkListStore *store;
    StartState *state;
    GPtrArray *apps;      /* Row*, sorted by name */
    GHashTable *by_id;    /* id -> Row* */
    Row calc, run, hint;
    char *cmd, *cat;
    char *query;
    gboolean menu_open, resident;
    int jobs, server;     /* jobs: running power actions or dialogs */
    guint reload_id;
} S;

static void refresh(void);
static void hide_menu(void);

/* ---- life of the process ---- */
static void fast_exit(void)
{
    ipc_remove_files(); /* GTK's own shutdown can take over a second */
    fflush(NULL);
    _exit(0);
}

static void job_finished(void)
{
    S.jobs = MAX(0, S.jobs - 1);
    if (!S.jobs && !S.resident && S.win && !gtk_widget_get_visible(S.win))
        fast_exit();
}

static void new_session(gpointer data)
{
    (void)data;
    setsid();
}

static void spawn(char **argv)
{
    g_autoptr(GError) error = NULL;

    if (!g_spawn_async(NULL, argv, NULL,
                       G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                       new_session, NULL, NULL, &error))
        start_log("cannot run %s: %s", argv[0], error->message);
}

/* ---- power actions ---- */
typedef struct {
    char *action;
    GPtrArray *commands;
    guint next;
    GString *errors;
    GPid pid;
    int err_fd, waited;
} Job;

static void power_error(const char *action, const char *message)
{
    start_log("power action %s failed: %s", action, message);
    S.jobs++; /* before hiding, so that the process does not leave */
    hide_menu();
    g_autofree char *title = g_strdup_printf(start_tr("power_failed"), start_tr(action));
    GtkWidget *d = gtk_message_dialog_new(NULL, 0, GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "%s", title);
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(d), "%s", message);
    gtk_window_set_title(GTK_WINDOW(d), start_tr("title"));
    gtk_window_set_keep_above(GTK_WINDOW(d), TRUE);
    gtk_window_set_position(GTK_WINDOW(d), GTK_WIN_POS_CENTER);
    gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
    job_finished();
}

static void job_end(Job *j)
{
    g_free(j->action);
    g_ptr_array_unref(j->commands);
    g_string_free(j->errors, TRUE);
    g_free(j);
    job_finished();
}

static void job_next(Job *j);

/* A command that still runs after two seconds counts as success (a screen locker stays). */
static gboolean job_poll(gpointer data)
{
    Job *j = data;
    int status = 0;
    pid_t done = waitpid(j->pid, &status, WNOHANG);

    if (done == 0) {
        j->waited += 50;
        if (j->waited < 2000) return G_SOURCE_CONTINUE;
        g_child_watch_add(j->pid, (GChildWatchFunc)g_spawn_close_pid, NULL); /* reap it later */
        close(j->err_fd);
        job_end(j);
        return G_SOURCE_REMOVE;
    }
    if (done == j->pid && WIFEXITED(status) && WEXITSTATUS(status) == 0) {
        close(j->err_fd);
        job_end(j);
        return G_SOURCE_REMOVE;
    }
    char text[2048];
    ssize_t n = lseek(j->err_fd, 0, SEEK_SET) == 0 ? read(j->err_fd, text, sizeof text - 1) : 0;
    text[MAX(n, 0)] = '\0';
    g_string_append_printf(j->errors, "%s ", n > 0 ? text : "the command failed");
    start_log("power %s failed: %s", j->action, n > 0 ? text : "");
    close(j->err_fd);
    job_next(j);
    return G_SOURCE_REMOVE;
}

static void job_next(Job *j)
{
    while (j->next < j->commands->len) {
        char **argv = g_ptr_array_index(j->commands, j->next++);
        g_autofree char *tmp = NULL;
        g_autoptr(GError) error = NULL;

        /* stderr goes to a file: a long running command must never get SIGPIPE */
        j->err_fd = g_file_open_tmp("nema-start-XXXXXX", &tmp, &error);
        if (j->err_fd < 0) break;
        g_unlink(tmp);
        start_log("power %s: %s", j->action, argv[0]);
        if (g_spawn_async_with_fds(NULL, argv, NULL,
                                   G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDOUT_TO_DEV_NULL,
                                   new_session, NULL, &j->pid, -1, -1, j->err_fd, &error)) {
            j->waited = 0;
            g_timeout_add(50, job_poll, j);
            return;
        }
        g_string_append_printf(j->errors, "%s ", error->message);
        close(j->err_fd);
    }
    g_autofree char *message = power_explain(j->errors->str);
    power_error(j->action, message);
    job_end(j);
}

/* ---- keyboard and pointer ---- */
static gboolean grab_input(gpointer data)
{
    GdkWindow *w = gtk_widget_get_window(S.win);

    (void)data;
    if (w && gtk_widget_get_visible(S.win)) {
        GdkSeat *seat = gdk_display_get_default_seat(gdk_display_get_default());
        GdkGrabStatus status = gdk_seat_grab(seat, w, GDK_SEAT_CAPABILITY_ALL, TRUE, NULL, NULL, NULL, NULL);
        if (status != GDK_GRAB_SUCCESS)
            start_log("input grab failed: %d", (int)status);
    }
    return G_SOURCE_REMOVE;
}

static void release_input(void)
{
    gdk_seat_ungrab(gdk_display_get_default_seat(gdk_display_get_default()));
}

static void hide_menu(void)
{
    if (!S.win) return;
    release_input();
    gtk_widget_hide(S.win);
    if (!S.resident && !S.jobs)
        fast_exit();
}

static void power_clicked(GtkButton *button, gpointer data)
{
    const char *action = data;
    GPtrArray *commands = power_plan(action, start_has_program);

    (void)button;
    if (!commands->len) {
        g_autofree char *message = power_missing_message(action);
        g_ptr_array_unref(commands);
        power_error(action, message);
        return;
    }
    if (power_needs_confirm(action)) {
        release_input();
        S.menu_open = TRUE;
        GtkWidget *d = gtk_message_dialog_new(GTK_WINDOW(S.win), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
                                              GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE, "%s?", start_tr(action));
        gtk_window_set_title(GTK_WINDOW(d), start_tr("title"));
        gtk_window_set_keep_above(GTK_WINDOW(d), TRUE);
        gtk_dialog_add_button(GTK_DIALOG(d), start_tr("cancel"), GTK_RESPONSE_CANCEL);
        gtk_dialog_add_button(GTK_DIALOG(d), start_tr(action), GTK_RESPONSE_YES);
        gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_CANCEL);
        int answer = gtk_dialog_run(GTK_DIALOG(d));
        gtk_widget_destroy(d);
        S.menu_open = FALSE;
        if (answer != GTK_RESPONSE_YES) {
            g_ptr_array_unref(commands);
            grab_input(NULL);
            return;
        }
    }
    Job *j = g_new0(Job, 1);
    j->action = g_strdup(action);
    j->commands = commands;
    j->errors = g_string_new(NULL);
    S.jobs++; /* before hiding, so that the process does not leave */
    hide_menu();
    job_next(j);
}

/* ---- applications ---- */
static void row_free(gpointer p)
{
    Row *r = p;
    start_item_free(r->item);
    g_clear_object(&r->app);
    g_clear_object(&r->icon);
    g_free(r->title);
    g_free(r->subtitle);
    g_free(r->value);
    g_free(r);
}

static int by_name(gconstpointer a, gconstpointer b)
{
    return strcmp((*(Row *const *)a)->item->name_n, (*(Row *const *)b)->item->name_n);
}

static void populate(void)
{
    GList *all = g_app_info_get_all();

    gtk_list_store_clear(S.store); /* it points into the old rows */
    g_hash_table_remove_all(S.by_id);
    g_ptr_array_set_size(S.apps, 0);
    for (GList *l = all; l; l = l->next) {
        GAppInfo *app = l->data;
        const char *name = g_app_info_get_display_name(app);

        if (!g_app_info_should_show(app) || !name || !*name) continue;
        const char *generic = "", *categories = "";
        const char *const *keywords = NULL;
        if (G_IS_DESKTOP_APP_INFO(app)) {
            GDesktopAppInfo *d = G_DESKTOP_APP_INFO(app);
            keywords = g_desktop_app_info_get_keywords(d);
            generic = g_desktop_app_info_get_generic_name(d);
            categories = g_desktop_app_info_get_categories(d);
        }
        Row *r = g_new0(Row, 1);
        r->kind = ROW_APP;
        r->item = start_item_new(g_app_info_get_id(app), name, generic, g_app_info_get_description(app),
                                 keywords, g_app_info_get_executable(app), categories);
        r->app = g_object_ref(app);
        r->title = g_strdup(name);
        r->subtitle = g_strdup(g_app_info_get_description(app));
        if (g_app_info_get_icon(app)) r->icon = g_object_ref(g_app_info_get_icon(app));
        g_ptr_array_add(S.apps, r);
    }
    g_list_free_full(all, g_object_unref);
    g_ptr_array_sort(S.apps, by_name);
    for (guint i = 0; i < S.apps->len; i++) {
        Row *r = g_ptr_array_index(S.apps, i);
        g_hash_table_insert(S.by_id, r->item->id, r);
    }
}

static gboolean is_favorite(const char *id)
{
    return S.state->favorites
        && g_ptr_array_find_with_equal_func(S.state->favorites, id, g_str_equal, NULL);
}

static char **app_ids(void)
{
    char **ids = g_new0(char *, S.apps->len + 1);
    for (guint i = 0; i < S.apps->len; i++)
        ids[i] = ((Row *)g_ptr_array_index(S.apps, i))->item->id;
    return ids; /* free with g_free: the strings belong to the rows */
}

static void resolve_favorites(void)
{
    if (S.state->favorites) return;
    g_autofree char **ids = app_ids();
    S.state->favorites = start_default_favorites((const char *const *)ids);
    start_state_save(S.state);
}

/* ---- the list ---- */
static Row *row_at(GtkTreeModel *model, GtkTreeIter *it)
{
    Row *r = NULL;
    gtk_tree_model_get(model, it, 0, &r, -1);
    return r;
}

static void add_row(Row *r)
{
    GtkTreeIter it;
    gtk_list_store_insert_with_values(S.store, &it, -1, 0, r, -1);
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

static void select_index(int index)
{
    int count = gtk_tree_model_iter_n_children(GTK_TREE_MODEL(S.store), NULL);
    GtkTreeIter it;

    if (!count) return;
    index = CLAMP(index, 0, count - 1);
    if (!gtk_tree_model_iter_nth_child(GTK_TREE_MODEL(S.store), &it, NULL, index)
        || row_at(GTK_TREE_MODEL(S.store), &it)->kind == ROW_HINT)
        return;
    GtkTreePath *path = gtk_tree_path_new_from_indices(index, -1);
    gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(S.view)), path);
    gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(S.view), path, NULL, FALSE, 0, 0);
    gtk_tree_path_free(path);
}

typedef struct { int score; Row *row; } Hit;

static int by_score(gconstpointer a, gconstpointer b)
{
    const Hit *x = a, *y = b;
    return x->score != y->score ? y->score - x->score : strcmp(x->row->item->name_n, y->row->item->name_n);
}

static void refresh(void)
{
    g_free(S.query);
    S.query = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(S.search))));
    gtk_list_store_clear(S.store);

    if (*S.query) {
        g_auto(GStrv) tokens = start_tokenize(S.query);
        g_autoptr(GArray) hits = g_array_new(FALSE, FALSE, sizeof(Hit));
        for (guint i = 0; i < S.apps->len; i++) {
            Row *r = g_ptr_array_index(S.apps, i);
            int score = start_match_score(r->item, tokens);
            if (!score) continue;
            StartUsage *u = g_hash_table_lookup(S.state->usage, r->item->id);
            Hit h = { score + (int)MIN(u ? u->count : 0, 20) * 3, r };
            g_array_append_val(hits, h);
        }
        g_array_sort(hits, by_score);
        char *result = start_calculate(S.query);
        if (result) {
            g_free(S.calc.title);
            g_free(S.calc.value);
            S.calc.title = g_strconcat("= ", result, NULL);
            S.calc.value = result;
            add_row(&S.calc);
        }
        for (guint i = 0; i < hits->len && i < 100; i++)
            add_row(g_array_index(hits, Hit, i).row);
        g_free(S.run.title);
        g_free(S.run.value);
        S.run.title = g_strconcat(start_tr("run"), S.query, NULL);
        S.run.value = g_strdup(S.query);
        add_row(&S.run);
    } else {
        g_autoptr(GPtrArray) recent = NULL;
        GPtrArray *ids = NULL;
        gboolean fav = !strcmp(S.cat, "fav"), rec = !strcmp(S.cat, "recent");
        guint added = 0;

        if (fav) ids = S.state->favorites;
        if (rec) {
            g_autofree char **all = app_ids();
            ids = recent = start_state_recent(S.state, (const char *const *)all, 15);
        }
        if (fav || rec) {
            for (guint i = 0; ids && i < ids->len; i++) {
                Row *r = g_hash_table_lookup(S.by_id, g_ptr_array_index(ids, i));
                if (r) { add_row(r); added++; }
            }
        } else
            for (guint i = 0; i < S.apps->len; i++) {
                Row *r = g_ptr_array_index(S.apps, i);
                if (!strcmp(S.cat, "all") || !strcmp(r->item->category, S.cat)) add_row(r);
            }
        if (!added && (fav || rec)) {
            g_auto(GStrv) lines = g_strsplit(start_tr(fav ? "no_fav" : "no_recent"), "\n", 2);
            g_free(S.hint.title);
            g_free(S.hint.subtitle);
            S.hint.title = g_strdup(lines[0]);
            S.hint.subtitle = g_strdup(lines[1]);
            add_row(&S.hint);
        }
    }
    gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(S.scroller)), 0);
    select_index(0);
}

static void icon_data(GtkTreeViewColumn *col, GtkCellRenderer *cell, GtkTreeModel *model, GtkTreeIter *it, gpointer u)
{
    static GIcon *fallback;
    Row *r = row_at(model, it);

    (void)col; (void)u;
    if (!fallback) fallback = g_themed_icon_new("application-x-executable");
    g_object_set(cell, "gicon", r->icon ? r->icon : fallback, "visible", r->kind != ROW_HINT, NULL);
}

static void text_data(GtkTreeViewColumn *col, GtkCellRenderer *cell, GtkTreeModel *model, GtkTreeIter *it, gpointer u)
{
    Row *r = row_at(model, it);
    g_autofree char *markup = r->subtitle && *r->subtitle
        ? g_markup_printf_escaped("%s\n<span size=\"small\" alpha=\"65%%\">%s</span>", r->title, r->subtitle)
        : g_markup_escape_text(r->title ? r->title : "", -1);

    (void)col; (void)u;
    g_object_set(cell, "markup", markup, NULL);
}

static void star_data(GtkTreeViewColumn *col, GtkCellRenderer *cell, GtkTreeModel *model, GtkTreeIter *it, gpointer u)
{
    Row *r = row_at(model, it);

    (void)col; (void)u;
    g_object_set(cell, "text", r->kind == ROW_APP && is_favorite(r->item->id) ? "★" : "", NULL);
}

/* ---- actions ---- */
static void activate_row(Row *r)
{
    if (r->kind == ROW_APP) {
        g_autoptr(GdkAppLaunchContext) ctx = gdk_display_get_app_launch_context(gdk_display_get_default());
        g_autoptr(GError) error = NULL;
        if (!g_app_info_launch(r->app, NULL, G_APP_LAUNCH_CONTEXT(ctx), &error)) {
            char *argv[] = { "notify-send", "-a", "Nema", "Nema Start", error->message, NULL };
            start_log("%s: %s", r->title, error->message);
            spawn(argv);
            return;
        }
        start_state_record_launch(S.state, r->item->id, -1);
        hide_menu();
    } else if (r->kind == ROW_CALC) {
        GtkClipboard *clip = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
        gtk_clipboard_set_text(clip, r->value, -1);
        gtk_clipboard_store(clip);
        hide_menu();
    } else if (r->kind == ROW_RUN) {
        char *argv[] = { "sh", "-c", r->value, NULL };
        spawn(argv);
        hide_menu();
    }
}

static void activate_selected(void)
{
    int index = selected_index();
    GtkTreeIter it;

    if (index >= 0 && gtk_tree_model_iter_nth_child(GTK_TREE_MODEL(S.store), &it, NULL, index))
        activate_row(row_at(GTK_TREE_MODEL(S.store), &it));
}

static void row_activated(GtkTreeView *view, GtkTreePath *path, GtkTreeViewColumn *col, gpointer u)
{
    GtkTreeIter it;

    (void)view; (void)col; (void)u;
    if (gtk_tree_model_get_iter(GTK_TREE_MODEL(S.store), &it, path))
        activate_row(row_at(GTK_TREE_MODEL(S.store), &it));
}

static gboolean selectable(GtkTreeSelection *sel, GtkTreeModel *model, GtkTreePath *path, gboolean selected, gpointer u)
{
    GtkTreeIter it;

    (void)sel; (void)selected; (void)u;
    if (!gtk_tree_model_get_iter(model, &it, path)) return FALSE;
    Row *r = row_at(model, &it);
    return !r || r->kind != ROW_HINT;
}

/* menu items keep a copy of the id or file name: the rows may be reloaded meanwhile */
static void toggle_favorite(GtkMenuItem *item, gpointer u)
{
    (void)u;
    start_state_toggle_favorite(S.state, g_object_get_data(G_OBJECT(item), "value"));
    if (!strcmp(S.cat, "fav") && !*S.query) refresh();
    else gtk_widget_queue_draw(S.view);
}

static void launch_admin(GtkMenuItem *item, gpointer u)
{
    char *argv[] = { "nema-admin", "app", g_object_get_data(G_OBJECT(item), "value"), NULL };

    (void)u;
    spawn(argv); /* before hiding: hiding may end the process */
    hide_menu();
}

static gboolean menu_closed(gpointer u)
{
    (void)u;
    S.menu_open = FALSE;
    if (gtk_widget_get_visible(S.win)) grab_input(NULL);
    return G_SOURCE_REMOVE;
}

static void menu_hidden(GtkWidget *menu, gpointer u)
{
    (void)menu; (void)u;
    g_timeout_add(200, menu_closed, NULL);
}

static void menu_add(const char *label, const char *value, GCallback callback)
{
    GtkWidget *item = gtk_menu_item_new_with_label(label);

    g_object_set_data_full(G_OBJECT(item), "value", g_strdup(value), g_free);
    g_signal_connect(item, "activate", callback, NULL);
    gtk_menu_shell_append(GTK_MENU_SHELL(S.menu), item);
}

static gboolean list_click(GtkWidget *view, GdkEventButton *event, gpointer u)
{
    GtkTreePath *path = NULL;
    GtkTreeIter it;
    Row *r = NULL;

    (void)u;
    if (event->button != 3
        || !gtk_tree_view_get_path_at_pos(GTK_TREE_VIEW(view), event->x, event->y, &path, NULL, NULL, NULL))
        return FALSE;
    if (gtk_tree_model_get_iter(GTK_TREE_MODEL(S.store), &it, path))
        r = row_at(GTK_TREE_MODEL(S.store), &it);
    if (!r || r->kind != ROW_APP) {
        gtk_tree_path_free(path);
        return FALSE;
    }
    gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(view)), path);
    gtk_tree_path_free(path);
    if (S.menu) gtk_widget_destroy(S.menu);
    S.menu = gtk_menu_new();
    gtk_menu_attach_to_widget(GTK_MENU(S.menu), view, NULL);
    g_signal_connect(S.menu, "destroy", G_CALLBACK(gtk_widget_destroyed), &S.menu);
    menu_add(start_tr(is_favorite(r->item->id) ? "del_fav" : "add_fav"), r->item->id, G_CALLBACK(toggle_favorite));
    const char *file = G_IS_DESKTOP_APP_INFO(r->app)
        ? g_desktop_app_info_get_filename(G_DESKTOP_APP_INFO(r->app)) : NULL;
    if (file && start_has_program("nema-admin"))
        menu_add(start_tr("admin"), file, G_CALLBACK(launch_admin));
    gtk_widget_show_all(S.menu);
    S.menu_open = TRUE;
    release_input(); /* the context menu needs the input for itself */
    g_signal_connect(S.menu, "hide", G_CALLBACK(menu_hidden), NULL);
    gtk_menu_popup_at_pointer(GTK_MENU(S.menu), (GdkEvent *)event);
    return TRUE;
}

/* ---- sidebar ---- */
static void category_selected(GtkListBox *box, GtkListBoxRow *row, gpointer u)
{
    (void)box; (void)u;
    if (!row) return;
    g_free(S.cat);
    S.cat = g_strdup(g_object_get_data(G_OBJECT(row), "key"));
    if (S.query && *S.query)
        gtk_entry_set_text(GTK_ENTRY(S.search), ""); /* this refreshes the list */
    else
        refresh();
}

static void select_category(const char *key)
{
    GList *rows = gtk_container_get_children(GTK_CONTAINER(S.sidebar));

    for (GList *l = rows; l; l = l->next)
        if (!strcmp(g_object_get_data(l->data, "key"), key))
            gtk_list_box_select_row(GTK_LIST_BOX(S.sidebar), l->data);
    g_list_free(rows);
}

static const char *home_category(void)
{
    return S.state->favorites && S.state->favorites->len ? "fav" : "all";
}

static void build_sidebar(const char *keep)
{
    static const char *const KEYS[] = { "fav", "recent", "all", "Settings", "Multimedia", "Development",
        "Education", "Games", "Graphics", "Internet", "Office", "Science", "System", "Utilities", "Other" };
    g_autofree char *wanted = g_strdup(keep);
    gboolean found = FALSE;

    GList *old = gtk_container_get_children(GTK_CONTAINER(S.sidebar));
    g_list_free_full(old, (GDestroyNotify)gtk_widget_destroy);
    for (gsize i = 0; i < G_N_ELEMENTS(KEYS); i++) {
        gboolean present = i < 3;
        for (guint a = 0; !present && a < S.apps->len; a++)
            present = !strcmp(((Row *)g_ptr_array_index(S.apps, a))->item->category, KEYS[i]);
        if (!present) continue;
        GtkWidget *row = gtk_list_box_row_new();
        GtkWidget *label = gtk_label_new(start_tr(KEYS[i]));
        gtk_label_set_xalign(GTK_LABEL(label), 0);
        g_object_set_data(G_OBJECT(row), "key", (gpointer)KEYS[i]);
        gtk_container_add(GTK_CONTAINER(row), label);
        gtk_widget_show_all(row);
        gtk_container_add(GTK_CONTAINER(S.sidebar), row);
        found |= wanted && !strcmp(wanted, KEYS[i]);
    }
    select_category(found ? wanted : home_category());
}

static gboolean reload_apps(gpointer u)
{
    g_autofree char *keep = g_strdup(S.cat);

    (void)u;
    S.reload_id = 0;
    populate();
    resolve_favorites();
    build_sidebar(keep);
    if (gtk_widget_get_visible(S.win)) refresh();
    return G_SOURCE_REMOVE;
}

static void apps_changed(GAppInfoMonitor *monitor, gpointer u)
{
    (void)monitor; (void)u;
    if (!S.reload_id) S.reload_id = g_timeout_add(1500, reload_apps, NULL); /* wait for bursts to end */
}

/* ---- window events ---- */
static gboolean key_press(GtkWidget *w, GdkEventKey *event, gpointer u)
{
    guint key = event->keyval;
    GdkModifierType mods = event->state & gtk_accelerator_get_default_mod_mask();

    (void)w; (void)u;
    /* the shortcuts that open Nema Start close it again */
    if ((key == GDK_KEY_F1 && mods == GDK_MOD1_MASK) || (key == GDK_KEY_Escape && mods == GDK_CONTROL_MASK)) {
        hide_menu();
    } else if (key == GDK_KEY_Escape) {
        if (*gtk_entry_get_text(GTK_ENTRY(S.search))) gtk_entry_set_text(GTK_ENTRY(S.search), "");
        else hide_menu();
    } else if (key == GDK_KEY_Down || key == GDK_KEY_Up) {
        select_index(selected_index() + (key == GDK_KEY_Down ? 1 : -1));
    } else if (key == GDK_KEY_Page_Down || key == GDK_KEY_Page_Up) {
        select_index(selected_index() + (key == GDK_KEY_Page_Down ? 8 : -8));
    } else
        return FALSE;
    return TRUE;
}

/* a click outside the window closes it (IceWM does not move focus on a desktop click) */
static gboolean button_press(GtkWidget *w, GdkEventButton *event, gpointer u)
{
    int x, y, width, height;

    (void)u;
    if (S.menu_open) return FALSE;
    gtk_window_get_position(GTK_WINDOW(w), &x, &y);
    gtk_window_get_size(GTK_WINDOW(w), &width, &height);
    if (event->x_root >= x && event->x_root < x + width && event->y_root >= y && event->y_root < y + height)
        return FALSE;
    hide_menu();
    return TRUE;
}

static gboolean hide_if_inactive(gpointer u)
{
    (void)u;
    if (gtk_widget_get_visible(S.win) && !gtk_window_is_active(GTK_WINDOW(S.win)) && !S.menu_open)
        hide_menu();
    return G_SOURCE_REMOVE;
}

static void active_changed(GObject *win, GParamSpec *spec, gpointer u)
{
    (void)spec; (void)u;
    if (!gtk_window_is_active(GTK_WINDOW(win)) && gtk_widget_get_visible(S.win) && !S.menu_open)
        g_timeout_add(150, hide_if_inactive, NULL);
}

static gboolean delete_event(GtkWidget *w, GdkEvent *e, gpointer u)
{
    (void)w; (void)e; (void)u;
    hide_menu();
    return TRUE;
}

/* ---- layout ---- */
static char *find_asset(const char *name)
{
    g_autofree char *exe = g_file_read_link("/proc/self/exe", NULL);
    g_autofree char *dir = g_path_get_dirname(exe ? exe : ".");
    g_autofree char *up = g_path_get_dirname(dir);
    char *path = g_build_filename(up, "share", "nema-start", name, NULL);

    if (g_file_test(path, G_FILE_TEST_EXISTS)) return path;
    g_free(path);
    return g_build_filename(up, "assets", name, NULL); /* source tree */
}

static void add_class(GtkWidget *w, const char *name)
{
    gtk_style_context_add_class(gtk_widget_get_style_context(w), name);
}

static void build_window(void)
{
    static const char *const POWER[][2] = {
        { "lock", "system-lock-screen-symbolic" }, { "suspend", "system-suspend-symbolic" },
        { "logout", "system-log-out-symbolic" }, { "reboot", "system-reboot-symbolic" },
        { "poweroff", "system-shutdown-symbolic" } };

    S.win = gtk_application_window_new(S.app);
    GtkWindow *win = GTK_WINDOW(S.win);
    gtk_window_set_title(win, start_tr("title"));
    gtk_window_set_decorated(win, FALSE);
    gtk_window_set_resizable(win, FALSE);
    gtk_window_set_skip_taskbar_hint(win, TRUE);
    gtk_window_set_skip_pager_hint(win, TRUE);
    gtk_window_set_keep_above(win, TRUE);
    gtk_window_set_role(win, "nema-start");
    add_class(S.win, "nema-start");
    GdkScreen *screen = gtk_widget_get_screen(S.win);
    GdkVisual *visual = gdk_screen_get_rgba_visual(screen);
    if (visual && gdk_screen_is_composited(screen)) {
        gtk_widget_set_visual(S.win, visual);
        add_class(S.win, "rounded");
    }

    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_container_set_border_width(GTK_CONTAINER(root), 14);
    gtk_container_add(GTK_CONTAINER(S.win), root);

    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    g_autofree char *logo = find_asset("nema-56.png");
    GdkPixbuf *pix = gdk_pixbuf_new_from_file_at_size(logo, 28, 28, NULL);
    if (pix) {
        gtk_box_pack_start(GTK_BOX(header), gtk_image_new_from_pixbuf(pix), FALSE, FALSE, 0);
        g_object_unref(pix);
    }
    GtkWidget *title = gtk_label_new(start_tr("title"));
    gtk_label_set_xalign(GTK_LABEL(title), 0);
    add_class(title, "title");
    gtk_box_pack_start(GTK_BOX(header), title, TRUE, TRUE, 0);
    const char *real = g_get_real_name();
    GtkWidget *user = gtk_label_new(!*real || !strcmp(real, "Unknown") ? g_get_user_name() : real);
    add_class(user, "user");
    gtk_box_pack_end(GTK_BOX(header), user, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(root), header, FALSE, FALSE, 0);

    S.search = gtk_search_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(S.search), start_tr("search"));
    gtk_box_pack_start(GTK_BOX(root), S.search, FALSE, FALSE, 0);

    GtkWidget *body = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    S.sidebar = gtk_list_box_new();
    add_class(S.sidebar, "sidebar");
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(S.sidebar), GTK_SELECTION_SINGLE);
    gtk_widget_set_size_request(S.sidebar, 150, -1);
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
    g_object_set(icon, "stock-size", GTK_ICON_SIZE_DND, "xpad", 6, "ypad", 6, NULL);
    gtk_tree_view_column_pack_start(column, icon, FALSE);
    gtk_tree_view_column_set_cell_data_func(column, icon, icon_data, NULL, NULL);
    GtkCellRenderer *text = gtk_cell_renderer_text_new();
    g_object_set(text, "ellipsize", PANGO_ELLIPSIZE_END, NULL);
    gtk_tree_view_column_pack_start(column, text, TRUE);
    gtk_tree_view_column_set_cell_data_func(column, text, text_data, NULL, NULL);
    GtkCellRenderer *star = gtk_cell_renderer_text_new();
    g_object_set(star, "xpad", 8, NULL);
    gtk_tree_view_column_pack_start(column, star, FALSE);
    gtk_tree_view_column_set_cell_data_func(column, star, star_data, NULL, NULL);
    gtk_tree_view_append_column(view, column);
    gtk_tree_view_set_fixed_height_mode(view, TRUE); /* needs the fixed-size column */
    GtkTreeSelection *selection = gtk_tree_view_get_selection(view);
    gtk_tree_selection_set_mode(selection, GTK_SELECTION_SINGLE);
    gtk_tree_selection_set_select_function(selection, selectable, NULL, NULL);
    S.scroller = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(S.scroller), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(S.scroller), S.view);
    gtk_box_pack_start(GTK_BOX(body), S.scroller, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(root), body, TRUE, TRUE, 0);

    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    GtkIconTheme *theme = gtk_icon_theme_get_default();
    for (gsize i = 0; i < G_N_ELEMENTS(POWER); i++) {
        GtkWidget *b = gtk_icon_theme_has_icon(theme, POWER[i][1])
            ? gtk_button_new_from_icon_name(POWER[i][1], GTK_ICON_SIZE_LARGE_TOOLBAR)
            : gtk_button_new_with_label(start_tr(POWER[i][0]));
        gtk_widget_set_tooltip_text(b, start_tr(POWER[i][0]));
        gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
        add_class(b, "power");
        if (i >= 3) add_class(b, "danger");
        g_signal_connect(b, "clicked", G_CALLBACK(power_clicked), (gpointer)POWER[i][0]);
        gtk_box_pack_start(GTK_BOX(bar), b, FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(root), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(root), bar, FALSE, FALSE, 0);

    S.state = start_state_new(NULL);
    S.cat = g_strdup("fav");
    S.query = g_strdup("");
    S.apps = g_ptr_array_new_with_free_func(row_free);
    S.by_id = g_hash_table_new(g_str_hash, g_str_equal);
    S.calc = (Row){ .kind = ROW_CALC, .subtitle = g_strdup(start_tr("copy")),
                    .icon = g_themed_icon_new("accessories-calculator") };
    S.run = (Row){ .kind = ROW_RUN, .icon = g_themed_icon_new("system-run") };
    S.hint = (Row){ .kind = ROW_HINT };

    g_signal_connect(S.search, "changed", G_CALLBACK(refresh), NULL);
    g_signal_connect(S.search, "activate", G_CALLBACK(activate_selected), NULL);
    g_signal_connect(S.sidebar, "row-selected", G_CALLBACK(category_selected), NULL);
    g_signal_connect(S.view, "row-activated", G_CALLBACK(row_activated), NULL);
    g_signal_connect(S.view, "button-press-event", G_CALLBACK(list_click), NULL);
    populate();
    resolve_favorites();
    build_sidebar(NULL);
    gtk_widget_add_events(S.win, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(S.win, "button-press-event", G_CALLBACK(button_press), NULL);
    g_signal_connect(S.win, "key-press-event", G_CALLBACK(key_press), NULL);
    g_signal_connect(S.win, "notify::is-active", G_CALLBACK(active_changed), NULL);
    g_signal_connect(S.win, "delete-event", G_CALLBACK(delete_event), NULL);
    /* applications can be installed or removed while Nema Start stays in memory */
    g_signal_connect(g_app_info_monitor_get(), "changed", G_CALLBACK(apps_changed), NULL);
}

/* ---- show ---- */
static void place(void)
{
    GdkDisplay *display = gdk_display_get_default();
    GdkRectangle area, geo;
    int x, y;

    gdk_device_get_position(gdk_seat_get_pointer(gdk_display_get_default_seat(display)), NULL, &x, &y);
    GdkMonitor *mon = gdk_display_get_monitor_at_point(display, x, y);
    if (!mon) return;
    gdk_monitor_get_workarea(mon, &area);
    gdk_monitor_get_geometry(mon, &geo);
    int width = MAX(320, MIN(WIDTH, area.width - 16));
    int height = MAX(320, MIN(HEIGHT, area.height - 16));
    gtk_widget_set_size_request(S.win, width, height);
    gtk_window_resize(GTK_WINDOW(S.win), width, height);
    /* taskbar at the top, or at the bottom (default) */
    gtk_window_move(GTK_WINDOW(S.win), area.x + 8, area.y > geo.y ? area.y + 8 : area.y + area.height - height - 8);
}

static void show_menu(void)
{
    gtk_entry_set_text(GTK_ENTRY(S.search), "");
    select_category(home_category());
    refresh();
    place();
    gtk_widget_show_all(S.win);
    gtk_window_present(GTK_WINDOW(S.win));
    GdkWindow *w = gtk_widget_get_window(S.win);
    if (w) gdk_window_focus(w, GDK_CURRENT_TIME);
    gtk_widget_grab_focus(S.search);
    g_timeout_add(60, grab_input, NULL);
}

static void dispatch(const char *cmd)
{
    if (!strcmp(cmd, "--quit")) fast_exit();
    if (!ipc_is_command(cmd)) return;
    if (!strcmp(cmd, "--daemon") && !S.resident) {
        S.resident = TRUE;
        g_application_hold(G_APPLICATION(S.app));
    }
    if (!S.win && strcmp(cmd, "--hide")) build_window();
    if (!S.win) {
        if (!S.resident) fast_exit();
        return;
    }
    if (!strcmp(cmd, "--daemon")) return;
    gboolean visible = gtk_widget_get_visible(S.win);
    if (!strcmp(cmd, "--show") || (!strcmp(cmd, "--toggle") && !visible))
        show_menu();
    else if (visible)
        hide_menu();
}

/* ---- control socket ---- */
static gboolean on_connection(int fd, GIOCondition cond, gpointer u)
{
    struct timeval timeout = { 0, 500000 };
    char cmd[64] = "";
    int conn = accept4(fd, NULL, NULL, SOCK_CLOEXEC);

    (void)cond; (void)u;
    if (conn < 0) return G_SOURCE_CONTINUE;
    setsockopt(conn, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
    ssize_t n = recv(conn, cmd, sizeof cmd - 1, 0);
    if (n > 0 && send(conn, "ok\n", 3, MSG_NOSIGNAL) < 0)
        start_log("could not answer");
    close(conn);
    if (n > 0) dispatch(g_strstrip(cmd));
    return G_SOURCE_CONTINUE;
}

static void control_listen(void)
{
    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    g_autofree char *path = ipc_path("sock");

    if (!path || strlen(path) >= sizeof addr.sun_path) return;
    strcpy(addr.sun_path, path);
    g_unlink(path); /* we hold the lock: it is stale */
    S.server = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (S.server < 0 || bind(S.server, (struct sockaddr *)&addr, sizeof addr) != 0 || chmod(path, 0600) != 0
        || listen(S.server, 8) != 0) {
        start_log("no control socket");
        return;
    }
    g_unix_fd_add(S.server, G_IO_IN, on_connection, NULL);
}

static void startup(GApplication *app, gpointer u)
{
    GtkCssProvider *css = gtk_css_provider_new();

    (void)app; (void)u;
    gtk_css_provider_load_from_data(css, CSS, -1, NULL);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(css),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
    control_listen();
    ipc_write_pid();
}

static void activate(GApplication *app, gpointer u)
{
    (void)app; (void)u;
    dispatch(S.cmd);
}

int start_ui_run(const char *cmd, char *program)
{
    char *argv[] = { program, NULL };

    S.cmd = g_strdup(cmd);
    prctl(PR_SET_NAME, "nema-start", 0, 0, 0);
    g_set_prgname("nema-start");
    g_set_application_name("Nema Start");
    if (start_is_arabic()) /* do not depend on GTK's translation files for right to left */
        gtk_widget_set_default_direction(GTK_TEXT_DIR_RTL);
    S.app = gtk_application_new("org.helwan.NemaStart", G_APPLICATION_NON_UNIQUE);
    g_signal_connect(S.app, "startup", G_CALLBACK(startup), NULL);
    g_signal_connect(S.app, "activate", G_CALLBACK(activate), NULL);
    int status = g_application_run(G_APPLICATION(S.app), 1, argv);
    ipc_remove_files();
    return status;
}
