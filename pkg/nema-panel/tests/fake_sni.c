/* A fake application indicator with a dbusmenu, used by dbusmenu-test.sh.
 * Usage: fake-sni <log-file> */
#include <gio/gio.h>
#include <stdio.h>
#include <string.h>

static const char *log_path;

static void note(const char *text)
{
    FILE *f = fopen(log_path, "a");
    if (f) {
        fprintf(f, "%s\n", text);
        fclose(f);
    }
}

static const char item_xml[] =
    "<node><interface name='org.kde.StatusNotifierItem'>"
    "<property name='Id' type='s' access='read'/><property name='Title' type='s' access='read'/>"
    "<property name='Status' type='s' access='read'/><property name='IconName' type='s' access='read'/>"
    "<property name='Menu' type='o' access='read'/><property name='ItemIsMenu' type='b' access='read'/>"
    "<method name='ContextMenu'><arg type='i' direction='in'/><arg type='i' direction='in'/></method>"
    "<method name='Activate'><arg type='i' direction='in'/><arg type='i' direction='in'/></method>"
    "<method name='SecondaryActivate'><arg type='i' direction='in'/><arg type='i' direction='in'/></method>"
    "</interface></node>";

static const char menu_xml[] =
    "<node><interface name='com.canonical.dbusmenu'>"
    "<method name='GetLayout'><arg type='i' direction='in'/><arg type='i' direction='in'/>"
    "<arg type='as' direction='in'/><arg type='u' direction='out'/>"
    "<arg type='(ia{sv}av)' direction='out'/></method>"
    "<method name='AboutToShow'><arg type='i' direction='in'/><arg type='b' direction='out'/></method>"
    "<method name='Event'><arg type='i' direction='in'/><arg type='s' direction='in'/>"
    "<arg type='v' direction='in'/><arg type='u' direction='in'/></method>"
    "</interface></node>";

/* the menu, in GVariant text form */
static const char layout[] =
    "(uint32 1, (0, {'children-display': <'submenu'>}, ["
    "<(1, {'label': <'_Open Window'>}, @av [])>,"
    "<(2, {'type': <'separator'>}, @av [])>,"
    "<(3, {'label': <'Mute'>, 'toggle-type': <'checkmark'>, 'toggle-state': <1>}, @av [])>,"
    "<(4, {'label': <'_More'>}, [<(5, {'label': <'Sub A'>}, @av [])>])>,"
    "<(6, {'label': <'Hidden thing'>, 'visible': <false>}, @av [])>,"
    "<(7, {'label': <'Quit later'>, 'enabled': <false>}, @av [])>,"
    "<(8, {'label': <'Quit'>}, @av [])>]))";

static void item_call(GDBusConnection *c, const char *sender, const char *path, const char *iface,
                      const char *method, GVariant *params, GDBusMethodInvocation *inv, gpointer data)
{
    (void)c; (void)sender; (void)path; (void)iface; (void)params; (void)data;
    char *line = g_strconcat("ITEM ", method, NULL);
    note(line);
    g_free(line);
    g_dbus_method_invocation_return_value(inv, NULL);
}

static GVariant *item_property(GDBusConnection *c, const char *sender, const char *path, const char *iface,
                               const char *name, GError **error, gpointer data)
{
    (void)c; (void)sender; (void)path; (void)iface; (void)error; (void)data;
    if (strcmp(name, "Menu") == 0)
        return g_variant_new_object_path("/MenuBar");
    if (strcmp(name, "ItemIsMenu") == 0)
        return g_variant_new_boolean(FALSE);
    const char *value = strcmp(name, "Id") == 0 ? "fake" :
                        strcmp(name, "Title") == 0 ? "Fake App" :
                        strcmp(name, "Status") == 0 ? "Active" : "applications-system";
    return g_variant_new_string(value);
}

static void menu_call(GDBusConnection *c, const char *sender, const char *path, const char *iface,
                      const char *method, GVariant *params, GDBusMethodInvocation *inv, gpointer data)
{
    (void)c; (void)sender; (void)path; (void)iface; (void)data;
    if (strcmp(method, "GetLayout") == 0) {
        note("GetLayout");
        GError *error = NULL;
        GVariant *reply = g_variant_parse(G_VARIANT_TYPE("(u(ia{sv}av))"), layout, NULL, NULL, &error);
        if (!reply)
            g_error("%s", error->message);
        g_dbus_method_invocation_return_value(inv, reply);
        g_variant_unref(reply);
    } else if (strcmp(method, "AboutToShow") == 0) {
        note("AboutToShow");
        g_dbus_method_invocation_return_value(inv, g_variant_new("(b)", FALSE));
    } else {
        int id = 0;
        const char *kind = "";
        g_variant_get_child(params, 0, "i", &id);
        g_variant_get_child(params, 1, "&s", &kind);
        char *line = g_strdup_printf("Event %d %s", id, kind);
        note(line);
        g_free(line);
        g_dbus_method_invocation_return_value(inv, NULL);
    }
}

static void export_object(GDBusConnection *c, const char *path, const char *xml,
                          const GDBusInterfaceVTable *table)
{
    GError *error = NULL;
    GDBusNodeInfo *info = g_dbus_node_info_new_for_xml(xml, &error);
    if (!info || !g_dbus_connection_register_object(c, path, info->interfaces[0], table, NULL, NULL, &error))
        g_error("%s", error->message);
}

static void on_bus(GDBusConnection *c, const char *name, gpointer data)
{
    (void)name; (void)data;
    static const GDBusInterfaceVTable item = { item_call, item_property, NULL, { 0 } };
    static const GDBusInterfaceVTable menu = { menu_call, NULL, NULL, { 0 } };
    export_object(c, "/StatusNotifierItem", item_xml, &item);
    export_object(c, "/MenuBar", menu_xml, &menu);
    note("objects");
}

static void on_name(GDBusConnection *c, const char *name, gpointer data)
{
    (void)data;
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_sync(c, "org.kde.StatusNotifierWatcher",
        "/StatusNotifierWatcher", "org.kde.StatusNotifierWatcher", "RegisterStatusNotifierItem",
        g_variant_new("(s)", name), NULL, G_DBUS_CALL_FLAGS_NONE, 3000, NULL, &error);
    if (!reply) {
        g_printerr("fake-sni: %s\n", error->message);
        g_clear_error(&error);
        return;
    }
    g_variant_unref(reply);
    note("registered");
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        g_printerr("usage: fake-sni <log-file>\n");
        return 2;
    }
    log_path = argv[1];
    g_bus_own_name(G_BUS_TYPE_SESSION, "org.kde.StatusNotifierItem-4242-1", G_BUS_NAME_OWNER_FLAGS_NONE,
                   on_bus, on_name, NULL, NULL, NULL);
    g_main_loop_run(g_main_loop_new(NULL, FALSE));
    return 0;
}
