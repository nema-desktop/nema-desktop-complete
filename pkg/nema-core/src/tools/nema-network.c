/* nema-network: the list of networks behind the panel's network icon:
 * connect, disconnect, Wi-Fi on/off. */
#include "nema-common.h"
#include "nema-network-logic.h"

#include <fcntl.h>
#include <gtk/gtk.h>
#include <string.h>
#include <sys/file.h>

#define LOCALE "C.UTF-8" /* keeps Arabic network names intact */

typedef enum { CONNECT, DOWN, RADIO } Kind;

typedef struct {
    Kind kind;
    char *arg;      /* ssid, uuid or "on"/"off" */
    char *password; /* CONNECT only, may be NULL */
    gboolean retried;
    int code;
    char *error;
} Job;

typedef struct {
    int code, wifi_code;
    gboolean on;
    char *active, *error, *networks, *message;
} Snapshot;

static gboolean ar, busy, filling;
static GtkWidget *window, *radio, *listing, *status;

static const char *t(const char *arabic, const char *english)
{
    return ar ? arabic : english;
}

static int nmcli(const char *const *argv, const char *input, guint timeout, char **out, char **err)
{
    return nema_run_full(argv, input, timeout, LOCALE, out, err);
}

#define NMCLI(timeout, out, err, ...) \
    nmcli((const char *const[]){ "nmcli", __VA_ARGS__, NULL }, NULL, timeout, out, err)

static void job_free(gpointer data)
{
    Job *job = data;

    g_free(job->arg);
    g_free(job->password);
    g_free(job->error);
    g_free(job);
}

static Job *job_new(Kind kind, const char *arg)
{
    Job *job = g_new0(Job, 1);

    job->kind = kind;
    job->arg = g_strdup(arg);
    return job;
}

static void refresh(const char *message);
static void start(Job *job);

static char *ask_password(const char *ssid)
{
    GtkWidget *dialog = gtk_dialog_new_with_buttons(ssid, GTK_WINDOW(window), GTK_DIALOG_MODAL,
                                                    t("إلغاء", "Cancel"), GTK_RESPONSE_CANCEL,
                                                    t("اتصال", "Connect"), GTK_RESPONSE_OK, NULL);
    GtkWidget *content = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
    GtkWidget *entry = gtk_entry_new();
    char *password = NULL;

    gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_OK);
    gtk_entry_set_visibility(GTK_ENTRY(entry), FALSE);
    gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
    gtk_container_add(GTK_CONTAINER(content), gtk_label_new(t("كلمة سر الشبكة", "Network password")));
    gtk_container_add(GTK_CONTAINER(content), entry);
    gtk_widget_show_all(dialog);
    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_OK)
        password = g_strdup(gtk_entry_get_text(GTK_ENTRY(entry)));
    gtk_widget_destroy(dialog);
    return password;
}

static void work(GTask *task, gpointer source, gpointer data, GCancellable *cancel)
{
    Job *job = data;

    (void)source;
    (void)cancel;
    if (job->kind == CONNECT) {
        g_autoptr(GPtrArray) argv = nema_connect_argv(job->arg, job->password != NULL);
        g_autofree char *input = job->password ? g_strconcat(job->password, "\n", NULL) : NULL;

        job->code = nmcli((const char *const *)argv->pdata, input, 90, NULL, &job->error);
    } else if (job->kind == DOWN) {
        job->code = NMCLI(90, NULL, &job->error, "connection", "down", "uuid", job->arg);
    } else {
        job->code = NMCLI(90, NULL, &job->error, "radio", "wifi", job->arg);
    }
    g_task_return_boolean(task, TRUE);
}

static void finished(GObject *source, GAsyncResult *result, gpointer data)
{
    Job *job = g_task_get_task_data(G_TASK(result));

    (void)source;
    (void)data;
    busy = FALSE;
    g_strstrip(job->error);
    if (job->code != 0 && job->kind == CONNECT && !job->retried && nema_needs_password(job->error)) {
        g_autofree char *password = ask_password(job->arg);

        if (password != NULL && *password != '\0') {
            Job *again = job_new(CONNECT, job->arg);

            again->password = g_strdup(password);
            again->retried = TRUE;
            start(again);
            return;
        }
    }
    refresh(job->code != 0 ? job->error : "");
}

/* Takes ownership of job. */
static void start(Job *job)
{
    GTask *task;

    if (busy) {
        job_free(job);
        return;
    }
    busy = TRUE;
    gtk_label_set_text(GTK_LABEL(status), t("جارٍ التنفيذ…", "Working…"));
    task = g_task_new(NULL, NULL, finished, NULL);
    g_task_set_task_data(task, job, job_free);
    g_task_run_in_thread(task, work);
    g_object_unref(task);
}

static void clicked(GtkButton *button, gpointer data)
{
    const Job *job = data;

    (void)button;
    start(job_new(job->kind, job->arg));
}

static void free_closure(gpointer data, GClosure *closure)
{
    (void)closure;
    job_free(data);
}

static void row(const char *text, const char *label, Kind kind, const char *arg)
{
    GtkWidget *line = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *name = gtk_label_new(text);
    GtkWidget *button = gtk_button_new_with_label(label);

    g_object_set(line, "margin", 6, NULL);
    gtk_label_set_xalign(GTK_LABEL(name), 0);
    gtk_box_pack_start(GTK_BOX(line), name, TRUE, TRUE, 0);
    g_signal_connect_data(button, "clicked", G_CALLBACK(clicked), job_new(kind, arg), free_closure, 0);
    gtk_box_pack_end(GTK_BOX(line), button, FALSE, FALSE, 0);
    gtk_list_box_insert(GTK_LIST_BOX(listing), line, -1);
}

static void snapshot_free(gpointer data)
{
    Snapshot *s = data;

    g_free(s->active);
    g_free(s->error);
    g_free(s->networks);
    g_free(s->message);
    g_free(s);
}

static void read_all(GTask *task, gpointer source, gpointer data, GCancellable *cancel)
{
    Snapshot *s = data;
    g_autofree char *radio_state = NULL;

    (void)source;
    (void)cancel;
    s->code = NMCLI(15, &s->active, &s->error, "-t", "-f", "UUID,TYPE,DEVICE,NAME", "connection", "show", "--active");
    (void)NMCLI(15, &radio_state, NULL, "radio", "wifi");
    s->on = strcmp(g_strstrip(radio_state), "enabled") == 0;
    if (s->on)
        (void)NMCLI(30, &s->networks, NULL, "-t", "-f", "IN-USE,SIGNAL,SECURITY,SSID",
                    "device", "wifi", "list", "--rescan", "auto");
    else
        s->networks = g_strdup("");
    g_task_return_boolean(task, TRUE);
}

static void show(GObject *source, GAsyncResult *result, gpointer data)
{
    Snapshot *s = g_task_get_task_data(G_TASK(result));
    g_autoptr(GPtrArray) wired = NULL;
    g_autoptr(GPtrArray) wifi = NULL;
    g_autoptr(GPtrArray) found = NULL;
    g_autoptr(GList) children = gtk_container_get_children(GTK_CONTAINER(listing));
    const char *message = s->message;

    (void)source;
    (void)data;
    for (GList *l = children; l != NULL; l = l->next)
        gtk_widget_destroy(l->data);
    filling = TRUE; /* setting the switch must not be taken as a click */
    gtk_switch_set_active(GTK_SWITCH(radio), s->on);
    filling = FALSE;
    nema_parse_active(s->active, &wired, &wifi);
    for (guint i = 0; i < wired->len; i++) {
        const NemaLink *link = g_ptr_array_index(wired, i);
        g_autofree char *text = g_strdup_printf("%s  (%s)", link->name, t("سلكي، متصل", "wired, connected"));

        row(text, t("قطع", "Disconnect"), DOWN, link->uuid);
    }
    found = nema_parse_wifi(s->networks);
    for (guint i = 0; i < found->len; i++) {
        const NemaWifi *n = g_ptr_array_index(found, i);
        g_autofree char *text = g_strdup_printf("%s%s  %ld%%%s", n->used ? "✓ " : "", n->ssid,
                                                n->signal, n->secure ? "  🔒" : "");

        if (n->used && wifi->len > 0)
            row(text, t("قطع", "Disconnect"), DOWN, ((NemaLink *)g_ptr_array_index(wifi, 0))->uuid);
        else
            row(text, t("اتصال", "Connect"), CONNECT, n->ssid);
    }
    gtk_widget_show_all(listing);
    g_strstrip(s->error);
    if (s->code != 0)
        message = *s->error ? s->error : t("NetworkManager لا يعمل", "NetworkManager is not running");
    else if (*message == '\0' && !s->on)
        message = t("الواي فاي مغلق", "Wi-Fi is off");
    else if (*message == '\0' && found->len == 0)
        message = t("لا توجد شبكات واي فاي", "No Wi-Fi networks found");
    gtk_label_set_text(GTK_LABEL(status), message);
}

static void refresh(const char *message)
{
    Snapshot *s = g_new0(Snapshot, 1);
    GTask *task;

    s->message = g_strdup(message);
    gtk_label_set_text(GTK_LABEL(status), t("جارٍ البحث…", "Searching…"));
    task = g_task_new(NULL, NULL, show, NULL);
    g_task_set_task_data(task, s, snapshot_free);
    g_task_run_in_thread(task, read_all);
    g_object_unref(task);
}

static void switched(GObject *widget, GParamSpec *param, gpointer data)
{
    (void)param;
    (void)data;
    if (!filling)
        start(job_new(RADIO, gtk_switch_get_active(GTK_SWITCH(widget)) ? "on" : "off"));
}

static void again(GtkButton *button, gpointer data)
{
    (void)button;
    (void)data;
    if (!busy)
        refresh("");
}

static void edit(GtkButton *button, gpointer data)
{
    const char *command[] = { "nm-connection-editor", NULL };

    (void)button;
    (void)data;
    nema_spawn_detached(command);
}

static gboolean key(GtkWidget *widget, GdkEventKey *event, gpointer data)
{
    (void)data;
    if (event->keyval != GDK_KEY_Escape)
        return FALSE;
    gtk_widget_destroy(widget);
    return TRUE;
}

/* A second click on the icon: the window is already open. */
static gboolean only_instance(void)
{
    const char *runtime = g_getenv("XDG_RUNTIME_DIR");
    g_autofree char *path = g_build_filename(runtime && *runtime ? runtime : g_get_home_dir(),
                                             "nema-network.lock", NULL);
    int fd = open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0600);

    if (fd < 0) {
        g_printerr("nema-network: cannot open %s\n", path);
        return FALSE;
    }
    return flock(fd, LOCK_EX | LOCK_NB) == 0; /* held until the process ends */
}

int main(int argc, char **argv)
{
    GtkWidget *box, *top, *label, *scroll, *bar, *button;
    g_autofree char *editor = NULL;

    if (!only_instance())
        return 0;
    gtk_init(&argc, &argv);
    ar = nema_lang_is_arabic();

    window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(window), t("الشبكة", "Network"));
    gtk_window_set_default_size(GTK_WINDOW(window), 380, 430);
    gtk_window_set_position(GTK_WINDOW(window), GTK_WIN_POS_MOUSE);
    gtk_window_set_keep_above(GTK_WINDOW(window), TRUE);
    box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(box), 10);
    gtk_container_add(GTK_CONTAINER(window), box);

    top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    label = gtk_label_new(t("الواي فاي", "Wi-Fi"));
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_box_pack_start(GTK_BOX(top), label, TRUE, TRUE, 0);
    radio = gtk_switch_new();
    gtk_box_pack_end(GTK_BOX(top), radio, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), top, FALSE, FALSE, 0);

    listing = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(listing), GTK_SELECTION_NONE);
    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_container_add(GTK_CONTAINER(scroll), listing);
    gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
    status = gtk_label_new(NULL);
    gtk_label_set_xalign(GTK_LABEL(status), 0);
    gtk_label_set_line_wrap(GTK_LABEL(status), TRUE);
    gtk_box_pack_start(GTK_BOX(box), status, FALSE, FALSE, 0);

    bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    button = gtk_button_new_with_label(t("تحديث", "Refresh"));
    g_signal_connect(button, "clicked", G_CALLBACK(again), NULL);
    gtk_box_pack_start(GTK_BOX(bar), button, FALSE, FALSE, 0);
    editor = g_find_program_in_path("nm-connection-editor");
    if (editor != NULL) {
        button = gtk_button_new_with_label(t("إعدادات الشبكة", "Network settings"));
        g_signal_connect(button, "clicked", G_CALLBACK(edit), NULL);
        gtk_box_pack_end(GTK_BOX(bar), button, FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);

    g_signal_connect(radio, "notify::active", G_CALLBACK(switched), NULL);
    g_signal_connect(window, "key-press-event", G_CALLBACK(key), NULL);
    g_signal_connect(window, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    gtk_widget_show_all(window);
    refresh("");
    gtk_main();
    return 0;
}
