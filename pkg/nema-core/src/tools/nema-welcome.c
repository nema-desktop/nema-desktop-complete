/* nema-welcome: shown at the first login (--first-run), or any time by hand. */
#include "nema-common.h"

#include <gtk/gtk.h>
#include <string.h>

int main(int argc, char **argv)
{
    g_autofree char *config = nema_config_home();
    g_autofree char *mark = g_build_filename(config, "nema", ".welcomed", NULL);
    g_autofree char *mark_dir = g_path_get_dirname(mark);
    g_autofree char *settings = NULL;
    gboolean ar = nema_lang_is_arabic();
    GtkWidget *dialog, *label;
    int response;

    for (int i = 1; i < argc; i++)
        if (strcmp(argv[i], "--first-run") == 0 && g_file_test(mark, G_FILE_TEST_EXISTS))
            return 0;
    gtk_init(&argc, &argv);

    dialog = gtk_dialog_new();
    gtk_window_set_title(GTK_WINDOW(dialog), "Nema");
    gtk_container_set_border_width(GTK_CONTAINER(dialog), 16);
    label = gtk_label_new(ar
        ? "أهلاً بك في نيما\n\nAlt+F1 القائمة\nSuper+E الملفات\nCtrl+Alt+T الطرفية\nSuper+V سجل الحافظة\nSuper+L قفل الشاشة"
        : "Welcome to Nema\n\nAlt+F1  menu\nSuper+E  files\nCtrl+Alt+T  terminal\nSuper+V  clipboard history\nSuper+L  lock");
    gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), label);
    settings = g_find_program_in_path("nema-settings");
    if (settings != NULL)
        gtk_dialog_add_button(GTK_DIALOG(dialog), ar ? "الإعدادات" : "Settings", 1);
    gtk_dialog_add_button(GTK_DIALOG(dialog), ar ? "ابدأ" : "Start", 0);
    gtk_widget_show_all(dialog);
    response = gtk_dialog_run(GTK_DIALOG(dialog));
    if (response == 1) {
        const char *command[] = { "nema-settings", NULL };

        nema_spawn_detached(command);
    }
    gtk_widget_destroy(dialog);
    if (g_mkdir_with_parents(mark_dir, 0777) != 0 ||
        !g_file_set_contents(mark, "", 0, NULL)) {
        g_printerr("nema-welcome: cannot write %s\n", mark);
        return 1;
    }
    return 0;
}
