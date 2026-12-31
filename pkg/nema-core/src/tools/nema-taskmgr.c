/* nema-taskmgr: a small task manager (Ctrl+Shift+Esc).
 *
 * Lists your processes with CPU and memory, refreshed every two seconds. "End task" asks a
 * process to quit (SIGTERM); "Force quit" ends it (SIGKILL, asks first). Only one window opens. */
#include "nema-i18n.h"
#include "nema-taskmgr-logic.h"

#include <gtk/gtk.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

enum { COL_NAME, COL_PID, COL_CPU, COL_MEMORY, COL_USER, COL_UID, N_COLS };

static struct {
    GtkWidget *window, *view, *search, *all_users, *status;
    GtkListStore *store;
    GtkTreeModel *filter, *sorted;
    GHashTable *rows;     /* pid -> GtkTreeIter */
    GHashTable *previous; /* pid -> NemaProcess */
    gint64 previous_time;
    guint64 busy, total;
    double cpu_total;
    char *language;
} ui;

/* translation with up to four %s */
static char *tr(const char *text, const char *a, const char *b, const char *c, const char *d)
{
    g_autofree char *translated = nema_translate(text, ui.language, NULL);
    const char *args[] = { a, b, c, d };
    guint n = a == NULL ? 0 : b == NULL ? 1 : c == NULL ? 2 : d == NULL ? 3 : 4;
    char *out;

    if (n == 0)
        return g_steal_pointer(&translated);
    out = nema_format(translated, args, n);
    return out != NULL ? out : nema_format(text, args, n);
}

static void refilter(void)
{
    gtk_tree_model_filter_refilter(GTK_TREE_MODEL_FILTER(ui.filter));
}

static gboolean visible(GtkTreeModel *model, GtkTreeIter *it, gpointer data)
{
    g_autofree char *name = NULL, *needle = NULL, *low = NULL;
    g_autofree char *number = NULL;
    int uid = 0, pid = 0;

    (void)data;
    gtk_tree_model_get(model, it, COL_NAME, &name, COL_PID, &pid, COL_UID, &uid, -1);
    if (!gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(ui.all_users)) && uid != (int)getuid())
        return FALSE;
    needle = g_utf8_strdown(gtk_entry_get_text(GTK_ENTRY(ui.search)), -1);
    g_strstrip(needle);
    if (*needle == '\0')
        return TRUE;
    low = g_utf8_strdown(name != NULL ? name : "", -1);
    number = g_strdup_printf("%d", pid);
    return strstr(low, needle) != NULL || strcmp(needle, number) == 0;
}

static int by_number(gconstpointer a, gconstpointer b)
{
    return GPOINTER_TO_INT(a) - GPOINTER_TO_INT(b);
}

static gboolean refresh(gpointer data)
{
    gint64 now = g_get_monotonic_time();
    double seconds = (double)(now - ui.previous_time) / G_USEC_PER_SEC;
    GHashTable *current = nema_processes_read("/proc");
    guint64 busy, total;
    gint64 used, memory;
    GHashTableIter iter;
    gpointer key, value;

    (void)data;
    /* new rows are added by process number, so equal values keep a steady order */
    GList *pids = g_list_sort(g_hash_table_get_keys(current), by_number);
    for (GList *l = pids; l != NULL; l = l->next) {
        key = l->data;
        const NemaProcess *p = g_hash_table_lookup(current, key);
        double cpu = nema_cpu_percent(g_hash_table_lookup(ui.previous, key), p, seconds);
        GtkTreeIter *it = g_hash_table_lookup(ui.rows, key);

        if (it == NULL) {
            it = g_new0(GtkTreeIter, 1);
            gtk_list_store_append(ui.store, it);
            g_hash_table_insert(ui.rows, key, it);
        }
        gtk_list_store_set(ui.store, it, COL_NAME, p->name, COL_PID, p->pid, COL_CPU, cpu, COL_MEMORY, p->rss,
                           COL_USER, p->user, COL_UID, (int)p->uid, -1);
    }
    g_list_free(pids);
    g_hash_table_iter_init(&iter, ui.rows);
    while (g_hash_table_iter_next(&iter, &key, &value))
        if (!g_hash_table_contains(current, key)) {
            gtk_list_store_remove(ui.store, value);
            g_hash_table_iter_remove(&iter);
        }
    g_hash_table_destroy(ui.previous);
    ui.previous = current;
    ui.previous_time = now;

    nema_cpu_times("/proc", &busy, &total);
    if (total > ui.total)
        ui.cpu_total = 100.0 * (double)(gint64)(busy - ui.busy) / (double)(total - ui.total);
    ui.busy = busy;
    ui.total = total;
    nema_memory("/proc", &used, &memory);
    {
        g_autofree char *cpu = g_strdup_printf("%.0f%%", ui.cpu_total);
        g_autofree char *a = nema_human(used);
        g_autofree char *b = nema_human(memory);
        g_autofree char *count = g_strdup_printf("%u", g_hash_table_size(current));
        g_autofree char *text = tr("CPU %s  ·  Memory %s of %s  ·  %s processes", cpu, a, b, count);

        gtk_label_set_text(GTK_LABEL(ui.status), text);
    }
    return G_SOURCE_CONTINUE;
}

static gboolean refresh_once(gpointer data)
{
    refresh(data);
    return G_SOURCE_REMOVE;
}

static void cell_text(GtkTreeViewColumn *column, GtkCellRenderer *cell, GtkTreeModel *model, GtkTreeIter *it,
                      gpointer data)
{
    g_autofree char *text = NULL;

    (void)column;
    if (GPOINTER_TO_INT(data) == COL_CPU) {
        double cpu = 0;

        gtk_tree_model_get(model, it, COL_CPU, &cpu, -1);
        text = g_strdup_printf("%.0f%%", cpu);
    } else {
        gint64 bytes = 0;

        gtk_tree_model_get(model, it, COL_MEMORY, &bytes, -1);
        text = nema_human(bytes);
    }
    g_object_set(cell, "text", text, NULL);
}

static void end_task(gboolean force)
{
    GtkTreeModel *model = NULL;
    GtkTreeIter it;
    g_autofree char *name = NULL;
    g_autoptr(GError) error = NULL;
    int pid = 0;

    if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(ui.view)), &model, &it))
        return;
    gtk_tree_model_get(model, &it, COL_NAME, &name, COL_PID, &pid, -1);
    if (force) {
        g_autofree char *title = tr("Force quit %s?", name, NULL, NULL, NULL);
        g_autofree char *detail = tr("Unsaved data in it is lost.", NULL, NULL, NULL, NULL);
        g_autofree char *yes = tr("Force quit", NULL, NULL, NULL, NULL);
        GtkWidget *dialog = gtk_message_dialog_new(GTK_WINDOW(ui.window), GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING,
                                                   GTK_BUTTONS_CANCEL, "%s", title);
        int answer;

        gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog), "%s", detail);
        gtk_dialog_add_button(GTK_DIALOG(dialog), yes, GTK_RESPONSE_OK);
        answer = gtk_dialog_run(GTK_DIALOG(dialog));
        gtk_widget_destroy(dialog);
        if (answer != GTK_RESPONSE_OK)
            return;
    }
    if (!nema_terminate(pid, force, &error)) {
        g_autofree char *why = tr(error->message, NULL, NULL, NULL, NULL);
        g_autofree char *text = tr("Cannot end this process: %s", why, NULL, NULL, NULL);
        GtkWidget *dialog = gtk_message_dialog_new(GTK_WINDOW(ui.window), GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR,
                                                   GTK_BUTTONS_CLOSE, "%s", text);

        gtk_dialog_run(GTK_DIALOG(dialog));
        gtk_widget_destroy(dialog);
        return;
    }
    g_timeout_add(400, refresh_once, NULL);
}

static void on_end(GtkButton *button, gpointer data)
{
    (void)button;
    end_task(GPOINTER_TO_INT(data));
}

static void on_row(GtkTreeView *view, GtkTreePath *path, GtkTreeViewColumn *column, gpointer data)
{
    (void)view;
    (void)path;
    (void)column;
    (void)data;
    end_task(FALSE);
}

static gboolean on_key(GtkWidget *widget, GdkEventKey *event, gpointer data)
{
    (void)widget;
    (void)data;
    if (event->keyval != GDK_KEY_Delete)
        return FALSE;
    end_task((event->state & GDK_SHIFT_MASK) != 0);
    return TRUE;
}

static void add_column(const char *title, int col, gboolean expand, int width)
{
    GtkCellRenderer *cell = gtk_cell_renderer_text_new();
    g_autofree char *shown = strcmp(title, "PID") == 0 ? g_strdup(title) : tr(title, NULL, NULL, NULL, NULL);
    GtkTreeViewColumn *column = gtk_tree_view_column_new_with_attributes(shown, cell, "text", col, NULL);

    g_object_set(cell, "ellipsize", PANGO_ELLIPSIZE_END, NULL);
    if (col == COL_PID || col == COL_CPU || col == COL_MEMORY)
        g_object_set(cell, "xalign", 1.0, NULL);
    if (col == COL_CPU || col == COL_MEMORY) {
        gtk_tree_view_column_clear_attributes(column, cell);
        gtk_tree_view_column_set_cell_data_func(column, cell, cell_text, GINT_TO_POINTER(col), NULL);
    }
    gtk_tree_view_column_set_sort_column_id(column, col);
    gtk_tree_view_column_set_resizable(column, TRUE);
    gtk_tree_view_column_set_expand(column, expand);
    if (width > 0) {
        gtk_tree_view_column_set_sizing(column, GTK_TREE_VIEW_COLUMN_FIXED);
        gtk_tree_view_column_set_fixed_width(column, width);
    } else {
        g_object_set(cell, "width-chars", 20, NULL);
    }
    gtk_tree_view_append_column(GTK_TREE_VIEW(ui.view), column);
}

static void build(GtkApplication *app)
{
    g_autofree char *title = tr("Task Manager", NULL, NULL, NULL, NULL);
    g_autofree char *search = tr("Search", NULL, NULL, NULL, NULL);
    g_autofree char *all = tr("Show processes of all users", NULL, NULL, NULL, NULL);
    g_autofree char *force_text = tr("Force quit", NULL, NULL, NULL, NULL);
    g_autofree char *end_text = tr("End task", NULL, NULL, NULL, NULL);
    GtkWidget *box, *top, *scroll, *bottom, *force, *end;

    ui.window = gtk_application_window_new(app);
    gtk_window_set_title(GTK_WINDOW(ui.window), title);
    gtk_window_set_default_size(GTK_WINDOW(ui.window), 780, 540);
    gtk_window_set_icon_name(GTK_WINDOW(ui.window), "utilities-system-monitor");
    ui.rows = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, g_free);
    ui.previous = g_hash_table_new(g_direct_hash, g_direct_equal);
    ui.previous_time = g_get_monotonic_time();
    nema_cpu_times("/proc", &ui.busy, &ui.total);

    box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_set_border_width(GTK_CONTAINER(box), 8);
    gtk_container_add(GTK_CONTAINER(ui.window), box);
    top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_pack_start(GTK_BOX(box), top, FALSE, FALSE, 0);
    ui.search = gtk_search_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(ui.search), search);
    g_signal_connect(ui.search, "search-changed", G_CALLBACK(refilter), NULL);
    gtk_box_pack_start(GTK_BOX(top), ui.search, TRUE, TRUE, 0);
    ui.all_users = gtk_check_button_new_with_label(all);
    g_signal_connect(ui.all_users, "toggled", G_CALLBACK(refilter), NULL);
    gtk_box_pack_start(GTK_BOX(top), ui.all_users, FALSE, FALSE, 0);

    ui.store = gtk_list_store_new(N_COLS, G_TYPE_STRING, G_TYPE_INT, G_TYPE_DOUBLE, G_TYPE_INT64, G_TYPE_STRING,
                                  G_TYPE_INT);
    ui.filter = gtk_tree_model_filter_new(GTK_TREE_MODEL(ui.store), NULL);
    gtk_tree_model_filter_set_visible_func(GTK_TREE_MODEL_FILTER(ui.filter), visible, NULL, NULL);
    ui.sorted = gtk_tree_model_sort_new_with_model(ui.filter);
    ui.view = gtk_tree_view_new_with_model(ui.sorted);
    gtk_tree_view_set_search_column(GTK_TREE_VIEW(ui.view), -1);
    g_signal_connect(ui.view, "row-activated", G_CALLBACK(on_row), NULL);
    g_signal_connect(ui.view, "key-press-event", G_CALLBACK(on_key), NULL);
    add_column("Name", COL_NAME, TRUE, 0);
    add_column("PID", COL_PID, FALSE, 80);
    add_column("CPU", COL_CPU, FALSE, 80);
    add_column("Memory", COL_MEMORY, FALSE, 110);
    add_column("User", COL_USER, FALSE, 110);
    gtk_tree_sortable_set_sort_column_id(GTK_TREE_SORTABLE(ui.sorted), COL_CPU, GTK_SORT_DESCENDING);
    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_container_add(GTK_CONTAINER(scroll), ui.view);
    gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);

    bottom = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_pack_start(GTK_BOX(box), bottom, FALSE, FALSE, 0);
    ui.status = gtk_label_new(NULL);
    gtk_label_set_xalign(GTK_LABEL(ui.status), 0);
    gtk_box_pack_start(GTK_BOX(bottom), ui.status, TRUE, TRUE, 0);
    force = gtk_button_new_with_label(force_text);
    g_signal_connect(force, "clicked", G_CALLBACK(on_end), GINT_TO_POINTER(TRUE));
    gtk_box_pack_end(GTK_BOX(bottom), force, FALSE, FALSE, 0);
    end = gtk_button_new_with_label(end_text);
    gtk_style_context_add_class(gtk_widget_get_style_context(end), "suggested-action");
    g_signal_connect(end, "clicked", G_CALLBACK(on_end), GINT_TO_POINTER(FALSE));
    gtk_box_pack_end(GTK_BOX(bottom), end, FALSE, FALSE, 0);

    refresh(NULL);
    g_timeout_add(2000, refresh, NULL);
    gtk_widget_show_all(ui.window);
}

static void activate(GtkApplication *app, gpointer data)
{
    (void)data;
    if (ui.window == NULL)
        build(app);
    gtk_window_present(GTK_WINDOW(ui.window));
}

int main(int argc, char **argv)
{
    g_autoptr(GtkApplication) app = NULL;
    char *only_name[] = { argv[0], NULL };

    if (argc > 1 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) {
        puts("nema-taskmgr: a small task manager (Ctrl+Shift+Esc).");
        return 0;
    }
    ui.language = nema_language();
    app = gtk_application_new("org.nema.TaskManager", G_APPLICATION_FLAGS_NONE);
    g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
    return g_application_run(G_APPLICATION(app), 1, only_name);
}
