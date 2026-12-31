/* nema-auth: Nema's polkit authentication agent (asks for the password of administrator actions). */
#define POLKIT_AGENT_I_KNOW_API_IS_SUBJECT_TO_CHANGE

#include "nema-auth-logic.h"
#include "nema-common.h"

#include <gtk/gtk.h>
#include <polkitagent/polkitagent.h>
#include <pwd.h>
#include <string.h>
#include <unistd.h>

#define PATH "/org/nema/PolkitAgent"
#define CANCELLED "org.freedesktop.PolicyKit1.Error.Cancelled"

static const char XML[] =
    "<node><interface name='org.freedesktop.PolicyKit1.AuthenticationAgent'>"
    "<method name='BeginAuthentication'><arg type='s' direction='in'/><arg type='s' direction='in'/>"
    "<arg type='s' direction='in'/><arg type='a{ss}' direction='in'/><arg type='s' direction='in'/>"
    "<arg type='a(sa{sv})' direction='in'/></method>"
    "<method name='CancelAuthentication'><arg type='s' direction='in'/></method></interface></node>";

typedef struct {
    char *cookie;
    GDBusMethodInvocation *invocation;
    GtkWidget *dialog, *entry, *note;
    PolkitAgentSession *session;
    guint32 uid;
    int tries;
} Job;

static GHashTable *jobs; /* cookie -> Job */
static gboolean arabic;

static void start(Job *job);

static void drop_session(Job *job, gboolean cancel)
{
    PolkitAgentSession *session = job->session;

    if (session == NULL)
        return;
    job->session = NULL;
    g_signal_handlers_disconnect_by_data(session, job);
    if (cancel)
        polkit_agent_session_cancel(session);
    g_object_unref(session);
}

static void finish(Job *job, gboolean ok)
{
    g_hash_table_steal(jobs, job->cookie);
    drop_session(job, !ok);
    gtk_widget_destroy(job->dialog);
    if (ok)
        g_dbus_method_invocation_return_value(job->invocation, NULL);
    else
        g_dbus_method_invocation_return_dbus_error(job->invocation, CANCELLED, "cancelled");
    g_free(job->cookie);
    g_free(job);
}

static void on_request(PolkitAgentSession *session, const char *prompt, gboolean echo, gpointer data)
{
    Job *job = data;

    (void)session;
    (void)prompt;
    gtk_entry_set_visibility(GTK_ENTRY(job->entry), echo);
    gtk_entry_set_text(GTK_ENTRY(job->entry), "");
    gtk_widget_set_sensitive(job->entry, TRUE);
    gtk_widget_grab_focus(job->entry);
}

static void on_completed(PolkitAgentSession *session, gboolean gained, gpointer data)
{
    Job *job = data;

    if (job->session != session)
        return;
    drop_session(job, FALSE);
    job->tries++;
    if (gained || job->tries >= 3) {
        finish(job, gained);
    } else {
        gtk_label_set_text(GTK_LABEL(job->note), arabic ? "كلمة السر غير صحيحة" : "Wrong password");
        start(job);
    }
}

static void on_show_error(PolkitAgentSession *session, const char *text, gpointer data)
{
    (void)session;
    gtk_label_set_text(GTK_LABEL(((Job *)data)->note), text);
}

static void start(Job *job)
{
    PolkitIdentity *identity = polkit_unix_user_new((gint)job->uid);

    job->session = polkit_agent_session_new(identity, job->cookie);
    g_object_unref(identity);
    g_signal_connect(job->session, "request", G_CALLBACK(on_request), job);
    g_signal_connect(job->session, "completed", G_CALLBACK(on_completed), job);
    g_signal_connect(job->session, "show-error", G_CALLBACK(on_show_error), job);
    polkit_agent_session_initiate(job->session);
}

static void on_response(GtkDialog *dialog, int code, gpointer data)
{
    Job *job = data;

    (void)dialog;
    if (code != GTK_RESPONSE_OK) {
        finish(job, FALSE);
    } else if (gtk_widget_get_sensitive(job->entry) && job->session != NULL) {
        gtk_widget_set_sensitive(job->entry, FALSE);
        polkit_agent_session_response(job->session, gtk_entry_get_text(GTK_ENTRY(job->entry)));
    }
}

static void begin(GDBusMethodInvocation *invocation, const char *message, const char *cookie, GVariant *identities)
{
    guint32 uid = 0;
    struct passwd *who;
    GtkWidget *area, *label, *ok;
    g_autofree char *text = NULL;
    Job *job;

    if (!nema_pick_uid(identities, (guint32)getuid(), &uid) || g_hash_table_contains(jobs, cookie)) {
        g_dbus_method_invocation_return_dbus_error(invocation, CANCELLED, "no user can authorize this");
        return;
    }
    who = getpwuid((uid_t)uid);
    job = g_new0(Job, 1);
    job->cookie = g_strdup(cookie);
    job->invocation = invocation;
    job->uid = uid;
    job->dialog = gtk_dialog_new();
    gtk_window_set_title(GTK_WINDOW(job->dialog), arabic ? "مطلوب تصريح" : "Authentication required");
    gtk_window_set_keep_above(GTK_WINDOW(job->dialog), TRUE);
    gtk_container_set_border_width(GTK_CONTAINER(job->dialog), 12);
    area = gtk_dialog_get_content_area(GTK_DIALOG(job->dialog));
    text = g_strdup_printf("%s\n(%s)", message, who != NULL ? who->pw_name : "?");
    label = gtk_label_new(text);
    gtk_label_set_line_wrap(GTK_LABEL(label), TRUE);
    gtk_container_add(GTK_CONTAINER(area), label);
    job->entry = gtk_entry_new();
    gtk_entry_set_visibility(GTK_ENTRY(job->entry), FALSE);
    gtk_entry_set_activates_default(GTK_ENTRY(job->entry), TRUE);
    gtk_widget_set_sensitive(job->entry, FALSE);
    job->note = gtk_label_new(NULL);
    gtk_label_set_line_wrap(GTK_LABEL(job->note), TRUE);
    gtk_container_add(GTK_CONTAINER(area), job->entry);
    gtk_container_add(GTK_CONTAINER(area), job->note);
    gtk_dialog_add_button(GTK_DIALOG(job->dialog), arabic ? "إلغاء" : "Cancel", GTK_RESPONSE_CANCEL);
    ok = gtk_dialog_add_button(GTK_DIALOG(job->dialog), arabic ? "موافق" : "OK", GTK_RESPONSE_OK);
    gtk_widget_set_can_default(ok, TRUE);
    gtk_dialog_set_default_response(GTK_DIALOG(job->dialog), GTK_RESPONSE_OK);
    g_signal_connect(job->dialog, "response", G_CALLBACK(on_response), job);
    g_hash_table_insert(jobs, job->cookie, job);
    gtk_widget_show_all(job->dialog);
    start(job);
}

/* only polkit itself may ask for a password */
static gboolean from_polkit(GDBusConnection *bus, const char *sender)
{
    g_autoptr(GVariant) reply = g_dbus_connection_call_sync(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "GetNameOwner", g_variant_new("(s)", "org.freedesktop.PolicyKit1"), NULL,
        G_DBUS_CALL_FLAGS_NONE, 5000, NULL, NULL);
    const char *owner = NULL;

    if (reply != NULL)
        g_variant_get(reply, "(&s)", &owner);
    return owner != NULL && g_strcmp0(sender, owner) == 0;
}

static void called(GDBusConnection *bus, const char *sender, const char *path, const char *interface,
                   const char *method, GVariant *params, GDBusMethodInvocation *invocation, gpointer data)
{
    (void)path;
    (void)interface;
    (void)data;
    if (!from_polkit(bus, sender)) {
        g_dbus_method_invocation_return_dbus_error(invocation, CANCELLED, "not allowed");
    } else if (strcmp(method, "BeginAuthentication") == 0) {
        const char *message, *cookie;
        g_autoptr(GVariant) identities = g_variant_get_child_value(params, 5);

        g_variant_get_child(params, 1, "&s", &message);
        g_variant_get_child(params, 4, "&s", &cookie);
        begin(invocation, message, cookie, identities);
    } else {
        const char *cookie;
        Job *job;

        g_variant_get(params, "(&s)", &cookie);
        job = g_hash_table_lookup(jobs, cookie);
        if (job != NULL)
            finish(job, FALSE);
        g_dbus_method_invocation_return_value(invocation, NULL);
    }
}

int main(int argc, char **argv)
{
    static const GDBusInterfaceVTable table = { called, NULL, NULL, { 0 } };
    const char *session_id = g_getenv("XDG_SESSION_ID");
    const char *lang = g_getenv("LANG");
    g_autoptr(GError) error = NULL;
    g_autoptr(GDBusConnection) bus = NULL;
    g_autoptr(GDBusNodeInfo) node = NULL;
    g_autoptr(GVariant) reply = NULL;
    GVariantBuilder details;

    if (session_id == NULL || *session_id == '\0' || !gtk_init_check(&argc, &argv))
        return 1;
    arabic = nema_lang_is_arabic();
    jobs = g_hash_table_new(g_str_hash, g_str_equal);
    bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &error);
    if (bus != NULL) {
        node = g_dbus_node_info_new_for_xml(XML, NULL);
        g_dbus_connection_register_object(bus, PATH, node->interfaces[0], &table, NULL, NULL, &error);
    }
    if (error == NULL) {
        g_variant_builder_init(&details, G_VARIANT_TYPE("a{sv}"));
        g_variant_builder_add(&details, "{sv}", "session-id", g_variant_new_string(session_id));
        reply = g_dbus_connection_call_sync(bus, "org.freedesktop.PolicyKit1", "/org/freedesktop/PolicyKit1/Authority",
            "org.freedesktop.PolicyKit1.Authority", "RegisterAuthenticationAgent",
            g_variant_new("((sa{sv})ss)", "unix-session", &details, lang != NULL ? lang : "C", PATH), NULL,
            G_DBUS_CALL_FLAGS_NONE, 10000, NULL, &error);
    }
    if (error != NULL) {
        g_printerr("nema-auth: %s\n", error->message);
        return 1;
    }
    gtk_main();
    return 0;
}
