/* nema-users: add, remove and change user accounts.  [--socket ID] embeds it in Nema Settings. */
#include "nema-common.h"
#include "nema-distro.h"
#include "nema-users-logic.h"

#include <gtk/gtk.h>
#include <gtk/gtkx.h>
#include <pwd.h>
#include <string.h>
#include <unistd.h>

static gboolean arabic;
static GtkWidget *listing;

static const char *t(const char *ar, const char *en)
{
    return arabic ? ar : en;
}

static const char *admin_group(void)
{
    return nema_manager("/etc/os-release") == NEMA_APT ? "sudo" : "wheel";
}

static const char *my_name(void)
{
    const struct passwd *p = getpwuid(getuid());

    return p != NULL ? p->pw_name : "";
}

static GPtrArray *users(void)
{
    g_autofree char *passwd = NULL, *group = NULL, *a = NULL, *b = NULL;

    g_file_get_contents("/etc/passwd", &passwd, NULL, NULL);
    g_file_get_contents("/etc/group", &group, NULL, NULL);
    a = g_utf8_make_valid(passwd != NULL ? passwd : "", -1);
    b = g_utf8_make_valid(group != NULL ? group : "", -1);
    return nema_users_parse(a, b, admin_group());
}

static int message(const char *text, GtkMessageType kind, GtkButtonsType buttons)
{
    GtkWidget *dialog = gtk_message_dialog_new(NULL, GTK_DIALOG_MODAL, kind, buttons, "%s", text);
    int answer = gtk_dialog_run(GTK_DIALOG(dialog));

    gtk_widget_destroy(dialog);
    return answer;
}

static void refresh(void)
{
    g_autoptr(GPtrArray) all = users();
    GList *rows = gtk_container_get_children(GTK_CONTAINER(listing));

    for (GList *l = rows; l != NULL; l = l->next)
        gtk_widget_destroy(l->data);
    g_list_free(rows);
    for (guint i = 0; i < all->len; i++) {
        const NemaUser *u = g_ptr_array_index(all, i);
        g_autofree char *text = g_strdup_printf("%s  (%s)%s%s", *u->full != '\0' ? u->full : u->name, u->name,
                                                u->admin ? "  —  " : "", u->admin ? t("مسؤول", "Administrator") : "");
        GtkWidget *row = gtk_list_box_row_new();
        GtkWidget *label = gtk_label_new(text);

        gtk_label_set_xalign(GTK_LABEL(label), 0);
        g_object_set(label, "margin", 8, NULL);
        g_object_set_data_full(G_OBJECT(row), "user", g_strdup(u->name), g_free);
        gtk_container_add(GTK_CONTAINER(row), label);
        gtk_container_add(GTK_CONTAINER(listing), row);
    }
    gtk_widget_show_all(listing);
}

/* -------------------------------------------- commands, in a thread */

typedef struct {
    char **argv;
    char *input;
    char *problem;
} Command;

static void command_free(gpointer data)
{
    Command *c = data;

    g_strfreev(c->argv);
    g_free(c->input);
    g_free(c->problem);
    g_free(c);
}

static gboolean command_done(gpointer data)
{
    Command *c = data;

    if (c->problem != NULL)
        message(c->problem, GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE);
    refresh();
    return G_SOURCE_REMOVE;
}

static gpointer command_thread(gpointer data)
{
    Command *c = data;
    g_autofree char *err = NULL;
    int code = nema_run_full((const char *const *)c->argv, c->input, 300, NULL, NULL, &err);

    if (code != 0)
        c->problem = g_strdup(*g_strstrip(err) != '\0' ? err : c->argv[0]);
    g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, command_done, c, command_free);
    return NULL;
}

/* takes argv and input */
static void run(char **argv, char *input)
{
    Command *c = g_new0(Command, 1);

    c->argv = argv;
    c->input = input;
    g_thread_unref(g_thread_new("command", command_thread, c));
}

/* ------------------------------------------------------------ actions */

static const char *selected(void)
{
    GtkListBoxRow *row = gtk_list_box_get_selected_row(GTK_LIST_BOX(listing));

    return row != NULL ? g_object_get_data(G_OBJECT(row), "user") : NULL;
}

/* count fields, the last one hidden; values receives new strings */
static gboolean ask(const char *title, const char *const *labels, int count, char **values, gboolean *admin)
{
    GtkWidget *dialog = gtk_dialog_new_with_buttons(title, NULL, GTK_DIALOG_MODAL, t("إلغاء", "Cancel"),
                                                    GTK_RESPONSE_CANCEL, t("موافق", "OK"), GTK_RESPONSE_OK, NULL);
    GtkWidget *area = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
    GtkWidget *entries[3] = { NULL };
    GtkWidget *check = NULL;
    gboolean ok;

    if (count > (int)G_N_ELEMENTS(entries))
        count = (int)G_N_ELEMENTS(entries);
    for (int i = 0; i < count; i++) {
        GtkWidget *label = gtk_label_new(labels[i]);

        gtk_label_set_xalign(GTK_LABEL(label), 0);
        gtk_container_add(GTK_CONTAINER(area), label);
        entries[i] = gtk_entry_new();
        gtk_entry_set_visibility(GTK_ENTRY(entries[i]), i != count - 1);
        gtk_container_add(GTK_CONTAINER(area), entries[i]);
    }
    if (count > 1) {
        check = gtk_check_button_new_with_label(t("مسؤول", "Administrator"));
        gtk_container_add(GTK_CONTAINER(area), check);
    }
    gtk_widget_show_all(dialog);
    ok = gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_OK;
    for (int i = 0; ok && i < count; i++)
        values[i] = g_strdup(gtk_entry_get_text(GTK_ENTRY(entries[i])));
    if (ok && check != NULL)
        *admin = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(check));
    gtk_widget_destroy(dialog);
    return ok;
}

static void add(void)
{
    const char *labels[] = { t("اسم المستخدم", "User name"), t("الاسم الكامل", "Full name"), t("كلمة السر", "Password") };
    char *v[3] = { NULL };
    gboolean admin = FALSE;
    const char *error = NULL;
    char *input = NULL;
    char **argv;

    if (!ask(t("مستخدم جديد", "New user"), labels, 3, v, &admin))
        return;
    argv = nema_user_add_argv(v[0], v[2], v[1], admin, admin_group(), arabic, &input, &error);
    if (argv != NULL)
        run(argv, input);
    else
        message(error, GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE);
    for (int i = 0; i < 3; i++)
        g_free(v[i]);
}

static void password(void)
{
    g_autofree char *name = g_strdup(selected());
    const char *labels[] = { t("كلمة السر", "Password") };
    g_autofree char *value = NULL;
    const char *error;

    if (name == NULL || !ask(t("كلمة سر جديدة", "New password"), labels, 1, &value, NULL))
        return;
    error = nema_user_check(name, value, NULL, arabic);
    if (error != NULL) {
        message(error, GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE);
    } else {
        const char *const argv[] = { "pkexec", "chpasswd", NULL };

        run(g_strdupv((char **)argv), g_strdup_printf("%s:%s\n", name, value));
    }
}

static void toggle_admin(void)
{
    g_autofree char *name = g_strdup(selected());
    g_autoptr(GPtrArray) all = users();
    gboolean is_admin = FALSE;

    if (name == NULL)
        return;
    for (guint i = 0; i < all->len; i++) {
        const NemaUser *u = g_ptr_array_index(all, i);

        if (strcmp(u->name, name) == 0)
            is_admin = u->admin;
    }
    if (is_admin && !nema_user_may_change(all, name, my_name())) {
        message(t("لا يمكن إلغاء صلاحيتك أو صلاحية آخر مسؤول", "You cannot demote yourself or the last administrator"),
                GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE);
    } else {
        const char *const argv[] = { "pkexec", "gpasswd", is_admin ? "-d" : "-a", name, admin_group(), NULL };

        run(g_strdupv((char **)argv), NULL);
    }
}

static void remove_user(void)
{
    g_autofree char *name = g_strdup(selected());
    g_autoptr(GPtrArray) all = users();
    g_autofree char *question = NULL;

    if (name == NULL)
        return;
    if (!nema_user_may_change(all, name, my_name())) {
        message(t("لا يمكن حذف حسابك أو آخر مسؤول", "You cannot remove yourself or the last administrator"),
                GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE);
        return;
    }
    question = arabic ? g_strdup_printf("حذف المستخدم %s؟ ملفاته ستبقى في مكانها.", name)
                      : g_strdup_printf("Remove the user %s? The files stay in place.", name);
    if (message(question, GTK_MESSAGE_QUESTION, GTK_BUTTONS_OK_CANCEL) == GTK_RESPONSE_OK) {
        const char *const argv[] = { "pkexec", "userdel", "--", name, NULL };

        run(g_strdupv((char **)argv), NULL);
    }
}

typedef void (*Action)(void);

static void clicked(GtkButton *button, gpointer data)
{
    (void)data;
    ((Action *)g_object_get_data(G_OBJECT(button), "action"))[0]();
}

int main(int argc, char **argv)
{
    static Action actions[] = { add, password, toggle_admin, remove_user };
    static const char *const names[][2] = {
        { "إضافة", "Add" }, { "كلمة السر", "Password" }, { "مسؤول / عادي", "Administrator / standard" }, { "حذف", "Remove" },
    };
    GtkWidget *window, *box, *bar;
    guint64 socket = 0;

    for (int i = 1; i + 1 < argc; i++)
        if (strcmp(argv[i], "--socket") == 0)
            socket = g_ascii_strtoull(argv[i + 1], NULL, 10);
    if (!gtk_init_check(&argc, &argv))
        return 1;
    arabic = nema_lang_is_arabic();
    if (socket != 0) {
        window = gtk_plug_new((Window)socket);
    } else {
        window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
        gtk_window_set_title(GTK_WINDOW(window), t("المستخدمون", "Users"));
        gtk_window_set_default_size(GTK_WINDOW(window), 600, 450);
    }
    box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(box), 16);
    gtk_container_add(GTK_CONTAINER(window), box);
    listing = gtk_list_box_new();
    gtk_box_pack_start(GTK_BOX(box), listing, TRUE, TRUE, 0);
    bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    for (gsize i = 0; i < G_N_ELEMENTS(actions); i++) {
        GtkWidget *button = gtk_button_new_with_label(t(names[i][0], names[i][1]));

        g_object_set_data(G_OBJECT(button), "action", &actions[i]);
        g_signal_connect(button, "clicked", G_CALLBACK(clicked), NULL);
        gtk_box_pack_start(GTK_BOX(bar), button, FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
    g_signal_connect(window, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    refresh();
    gtk_widget_show_all(window);
    gtk_main();
    return 0;
}
