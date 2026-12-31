/* The window shown after `nema-report --gui`: where the report was saved and how to send it.
 * A GTK window, because xmessage cannot draw Arabic. Nothing is sent by itself.
 *
 * Usage: nema-report-dialog <report-file> <issues-url>
 */
#include <gtk/gtk.h>
#include <unistd.h>

/* the language of the session: Arabic only for an Arabic system, English for everyone else */
static gboolean arabic_session(void)
{
    static const char *const names[] = { "LC_ALL", "LC_MESSAGES", "LANG" };
    for (gsize i = 0; i < G_N_ELEMENTS(names); i++) {
        const char *value = g_getenv(names[i]);
        if (value && *value)
            return g_str_has_prefix(value, "ar");
    }
    return FALSE;
}

static void new_session(gpointer data)
{
    (void)data;
    setsid();   /* the browser must outlive this window */
}

int main(int argc, char **argv)
{
    gtk_init(&argc, &argv);
    if (argc != 3) {
        g_printerr("usage: nema-report-dialog <report-file> <issues-url>\n");
        return 2;
    }
    const char *saved = argv[1];
    char *url = argv[2];
    const gboolean ar = arabic_session();

    GtkWidget *dialog = gtk_message_dialog_new(NULL, 0, GTK_MESSAGE_INFO, GTK_BUTTONS_NONE, "%s",
                                               ar ? "التقرير جاهز" : "Your report is ready");
    gtk_message_dialog_format_secondary_text(
        GTK_MESSAGE_DIALOG(dialog), "%s\n\n%s\n\n%s\n%s",
        ar ? "١. دوس «فتح صفحة الإبلاغ».\n٢. اكتب المشكلة واسحب الملف ده في الصفحة."
           : "1. Press “Open the report page”.\n2. Describe the problem and drag this file into the page.",
        saved,
        ar ? "محتاج حساب GitHub. مفيش حاجة بتتبعت لوحدها."
           : "You need a GitHub account. Nothing is sent by itself.",
        url);

    /* let the person select and copy the path and the address */
    GtkWidget *area = gtk_message_dialog_get_message_area(GTK_MESSAGE_DIALOG(dialog));
    GList *children = gtk_container_get_children(GTK_CONTAINER(area));
    for (GList *l = children; l; l = l->next)
        if (GTK_IS_LABEL(l->data))
            gtk_label_set_selectable(GTK_LABEL(l->data), TRUE);
    g_list_free(children);

    gtk_dialog_add_button(GTK_DIALOG(dialog), ar ? "إغلاق" : "Close", GTK_RESPONSE_CLOSE);
    gtk_dialog_add_button(GTK_DIALOG(dialog), ar ? "فتح صفحة الإبلاغ" : "Open the report page",
                          GTK_RESPONSE_OK);
    gtk_window_set_title(GTK_WINDOW(dialog), "Nema");

    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_OK) {
        char open_program[] = "xdg-open";
        char *command[] = { open_program, url, NULL };
        GError *error = NULL;
        if (!g_spawn_async(NULL, command, NULL, G_SPAWN_SEARCH_PATH, new_session, NULL, NULL, &error)) {
            g_printerr("nema-report-dialog: %s\n", error->message);
            g_clear_error(&error);
        }
    }
    gtk_widget_destroy(dialog);
    return 0;
}
