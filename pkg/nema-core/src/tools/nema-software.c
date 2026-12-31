/* nema-software: find, install, remove and update programs (pacman, apt, dnf).  [--socket ID] embeds it. */
#include "nema-common.h"
#include "nema-software-logic.h"

#include <fcntl.h>
#include <glib/gstdio.h>
#include <gtk/gtk.h>
#include <gtk/gtkx.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static const char *const INTERNET[] = { "firefox", "chromium", "thunderbird", "telegram-desktop", "qbittorrent", NULL };
static const char *const OFFICE[] = { "libreoffice-fresh", "libreoffice-fresh-ar", "zathura", "xournalpp", NULL };
static const char *const MEDIA[] = { "vlc", "mpv", "gimp", "inkscape", "obs-studio", "audacity", NULL };
static const char *const TOOLS[] = { "geany", "gparted", "timeshift", "keepassxc", "htop", NULL };

static struct {
    gboolean arabic, busy;
    NemaManager pm;
    GtkWidget *listing, *status, *search;
    guint generation; /* only the answer to the last question is shown */
    int kind;         /* -1: nothing asked yet */
    char *text;
    const char *const *names;
    /* the running transaction */
    GPid pid;
    char *log;
} ui = { .kind = -1 };

static const char *t(const char *ar, const char *en)
{
    return ui.arabic ? ar : en;
}

static void set_status(const char *text)
{
    gtk_label_set_text(GTK_LABEL(ui.status), text);
}

static char *run_query(const char *const *argv, void *data)
{
    char *out = NULL;

    (void)data;
    nema_run(argv, 180, TRUE, &out, NULL);
    return out;
}

static gboolean question(const char *text)
{
    GtkWidget *dialog = gtk_message_dialog_new(NULL, GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_OK_CANCEL,
                                               "%s", text);
    gboolean ok = gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_OK;

    gtk_widget_destroy(dialog);
    return ok;
}

/* first 25 names, one per line */
static char *some_of(const GPtrArray *lines)
{
    GString *out = g_string_new(NULL);

    for (guint i = 0; i < lines->len && i < 25; i++)
        g_string_append_printf(out, "%s%s", i > 0 ? "\n" : "", (const char *)g_ptr_array_index(lines, i));
    return g_string_free(out, FALSE);
}

static void show(NemaFind kind, const char *text, const char *const *names);

/* ------------------------------------------------ install and remove */

static char *log_tail(void)
{
    g_autofree char *raw = NULL;
    g_autofree char *text = NULL;
    glong length;

    g_file_get_contents(ui.log, &raw, NULL, NULL);
    text = g_utf8_make_valid(raw != NULL ? raw : "", -1);
    length = g_utf8_strlen(text, -1);
    return g_strdup(length > 600 ? g_utf8_offset_to_pointer(text, length - 600) : text);
}

static gboolean poll_transaction(gpointer data)
{
    g_autofree char *tail = log_tail();
    g_autofree char *text = NULL;
    int status = 0;

    (void)data;
    set_status(tail != NULL && *tail != '\0' ? tail : t("جارٍ العمل…", "Working…"));
    if (waitpid(ui.pid, &status, WNOHANG) == 0)
        return G_SOURCE_CONTINUE;
    ui.busy = FALSE;
    text = g_strconcat(WIFEXITED(status) && WEXITSTATUS(status) == 0 ? t("تم", "Done") : t("فشلت العملية", "Failed"),
                       "\n", tail != NULL ? tail : "", NULL);
    set_status(text);
    if (ui.kind >= 0) {
        g_autofree char *last = g_strdup(ui.text);

        show((NemaFind)ui.kind, last, ui.names);
    }
    return G_SOURCE_REMOVE;
}

static void new_session(gpointer data)
{
    (void)data;
    (void)setsid();
}

/* Output goes to a file, not a pipe: closing this window must not stop pacman half way. */
static void transaction(char **argv)
{
    g_autofree char *cache = g_build_filename(g_get_home_dir(), ".cache", "nema", NULL);
    g_auto(GStrv) environment = g_environ_setenv(g_get_environ(), "LC_ALL", "C", TRUE);
    g_autoptr(GError) error = NULL;
    int log, null;
    gboolean started;

    g_free(ui.log);
    ui.log = g_build_filename(cache, "software.log", NULL);
    g_mkdir_with_parents(cache, 0755);
    log = open(ui.log, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    null = open("/dev/null", O_RDONLY | O_CLOEXEC);
    started = log >= 0 && null >= 0
              && g_spawn_async_with_fds(NULL, argv, environment, G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_SEARCH_PATH,
                                        new_session, NULL, &ui.pid, null, log, log, &error);
    if (log >= 0)
        close(log);
    if (null >= 0)
        close(null);
    if (!started) {
        ui.busy = FALSE;
        set_status(error != NULL ? error->message : ui.log);
        return;
    }
    g_timeout_add(500, poll_transaction, NULL);
}

typedef struct {
    char *action, *name;
    int code;
    char *out, *err;
} Check;

static gboolean checked(gpointer data)
{
    Check *c = data;
    g_autoptr(GPtrArray) names = nema_planned(c->out, ui.pm);
    g_autofree char *essential = nema_blocked(c->action, names);
    int code = c->code;
    const char *problem = c->err != NULL ? c->err : "";
    g_autofree char *tail = NULL;

    if (ui.pm == NEMA_DNF) { /* --assumeno always ends with status 1 */
        gboolean listed = FALSE;

        for (guint i = 0; i < names->len; i++)
            listed |= strcmp(g_ptr_array_index(names, i), c->name) == 0;
        code = listed ? 0 : 1; /* a plan that is not understood: do nothing */
        if (!listed && *problem == '\0') {
            glong n = g_utf8_strlen(c->out, -1);

            tail = g_strdup(n > 300 ? g_utf8_offset_to_pointer(c->out, n - 300) : c->out);
            problem = tail != NULL ? tail : "";
        }
    }
    if (code != 0 || *essential != '\0') {
        g_autofree char *text = *problem != '\0'
            ? g_strdup(problem)
            : g_strconcat(t("لا يمكن حذف مكونات أساسية: ", "Essential parts cannot be removed: "), essential, NULL);

        ui.busy = FALSE;
        set_status(text);
    } else {
        g_autofree char *list = some_of(names);
        g_autofree char *more = names->len > 25 ? g_strdup_printf("\n… %u", names->len) : g_strdup("");
        g_autofree char *text = g_strconcat(strcmp(c->action, "install") == 0 ? t("تثبيت", "Install") : t("حذف", "Remove"),
                                            ":\n", list, more, NULL);
        g_auto(GStrv) argv = nema_package_argv(c->action, c->name, ui.pm);

        if (question(text) && argv != NULL) {
            transaction(argv);
        } else {
            ui.busy = FALSE;
            set_status("");
        }
    }
    g_free(c->action);
    g_free(c->name);
    g_free(c->out);
    g_free(c->err);
    g_free(c);
    return G_SOURCE_REMOVE;
}

static gpointer check_thread(gpointer data)
{
    Check *c = data;
    g_auto(GStrv) argv = nema_preview_argv(c->action, c->name, ui.pm);

    c->code = nema_run((const char *const *)argv, 180, TRUE, &c->out, &c->err);
    g_idle_add(checked, c);
    return NULL;
}

static void change(GtkButton *button, gpointer data)
{
    const char *name = g_object_get_data(G_OBJECT(button), "name");
    const char *action = data;
    g_auto(GStrv) argv = nema_preview_argv(action, name, ui.pm);
    Check *c;

    if (ui.busy)
        return;
    if (argv == NULL) {
        set_status(name);
        return;
    }
    ui.busy = TRUE;
    set_status(t("جارٍ الفحص…", "Checking…"));
    c = g_new0(Check, 1);
    c->action = g_strdup(action);
    c->name = g_strdup(name);
    g_thread_unref(g_thread_new("check", check_thread, c));
}

/* ------------------------------------------------------------ listing */

static void fill(const GPtrArray *packages)
{
    static char install[] = "install", removal[] = "remove";
    GList *rows = gtk_container_get_children(GTK_CONTAINER(ui.listing));

    for (GList *l = rows; l != NULL; l = l->next)
        gtk_widget_destroy(l->data);
    g_list_free(rows);
    for (guint i = 0; i < packages->len && i < 150; i++) {
        const NemaPackage *p = g_ptr_array_index(packages, i);
        g_autofree char *text = g_strdup_printf("%s  %s\n%s", p->name, p->version, p->description);
        GtkWidget *line = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        GtkWidget *label = gtk_label_new(text);
        GtkWidget *button = gtk_button_new_with_label(p->installed ? t("حذف", "Remove") : t("تثبيت", "Install"));

        g_object_set(line, "margin", 6, NULL);
        gtk_label_set_xalign(GTK_LABEL(label), 0);
        gtk_label_set_line_wrap(GTK_LABEL(label), TRUE);
        gtk_box_pack_start(GTK_BOX(line), label, TRUE, TRUE, 0);
        gtk_widget_set_valign(button, GTK_ALIGN_CENTER);
        g_object_set_data_full(G_OBJECT(button), "name", g_strdup(p->name), g_free);
        g_signal_connect(button, "clicked", G_CALLBACK(change), p->installed ? removal : install);
        gtk_box_pack_end(GTK_BOX(line), button, FALSE, FALSE, 0);
        gtk_container_add(GTK_CONTAINER(ui.listing), line);
    }
    gtk_widget_show_all(ui.listing);
    set_status(packages->len > 0 ? "" : t("لا توجد نتائج", "No results"));
}

typedef struct {
    NemaFind kind;
    char *text;
    const char *const *names;
    guint generation;
    GPtrArray *found;
} Search;

static gboolean found(gpointer data)
{
    Search *s = data;

    if (s->generation == ui.generation)
        fill(s->found);
    g_ptr_array_unref(s->found);
    g_free(s->text);
    g_free(s);
    return G_SOURCE_REMOVE;
}

static gpointer search_thread(gpointer data)
{
    Search *s = data;

    s->found = nema_find(s->kind, s->text, s->names, ui.pm, run_query, NULL);
    g_idle_add(found, s);
    return NULL;
}

static void show(NemaFind kind, const char *text, const char *const *names)
{
    Search *s = g_new0(Search, 1);

    ui.kind = (int)kind;
    g_free(ui.text);
    ui.text = g_strdup(text);
    ui.names = names;
    s->kind = kind;
    s->text = g_strdup(text);
    s->names = names;
    s->generation = ++ui.generation;
    set_status(t("جارٍ التحميل…", "Loading…"));
    g_thread_unref(g_thread_new("search", search_thread, s));
}

/* ------------------------------------------------------------ updates */

typedef struct {
    int code;
    GPtrArray *lines;
    char *err;
} Updates;

static gboolean updates_found(gpointer data)
{
    Updates *u = data;

    if (u->code == 2) {
        set_status(t("النظام محدث", "The system is up to date"));
    } else if (u->code != 0) {
        set_status(u->err != NULL && *u->err != '\0' ? u->err : t("تعذر البحث عن تحديثات", "Could not check for updates"));
    } else if (!ui.busy) {
        g_autofree char *list = some_of(u->lines);
        g_autofree char *text = g_strconcat(t("تحديث النظام؟", "Update the system?"), "\n", list, NULL);

        if (question(text)) {
            const char *command = ui.pm == NEMA_APT   ? "sudo apt update && sudo apt upgrade"
                                  : ui.pm == NEMA_DNF ? "sudo dnf upgrade --refresh"
                                                      : "sudo pacman -Syu";
            const char *const argv[] = { "xterm", "-hold", "-e", "sh", "-c", command, NULL };

            if (nema_spawn_detached(argv))
                set_status(t("أكمل التحديث في نافذة الطرفية", "Finish the update in the terminal window"));
            else
                set_status("xterm");
        }
    }
    g_ptr_array_unref(u->lines);
    g_free(u->err);
    g_free(u);
    return G_SOURCE_REMOVE;
}

static gpointer updates_thread(gpointer data)
{
    Updates *u = data;
    g_autofree char *out = NULL;
    int code = nema_run(nema_updates_argv(ui.pm), 180, TRUE, &out, &u->err);

    u->code = nema_parse_updates(ui.pm, code, out, &u->lines);
    g_idle_add(updates_found, u);
    return NULL;
}

static void updates(void)
{
    set_status(t("جارٍ البحث عن تحديثات…", "Looking for updates…"));
    g_thread_unref(g_thread_new("updates", updates_thread, g_new0(Updates, 1)));
}

/* ------------------------------------------------------------- window */

static void featured(GtkButton *button, gpointer data)
{
    (void)data;
    show(NEMA_FIND_FEATURED, NULL, g_object_get_data(G_OBJECT(button), "names"));
}

static void installed(void)
{
    show(NEMA_FIND_INSTALLED, NULL, NULL);
}

static void searched(GtkEntry *entry, gpointer data)
{
    g_autofree char *text = g_strstrip(g_strdup(gtk_entry_get_text(entry)));

    (void)data;
    if (*text != '\0')
        show(NEMA_FIND_SEARCH, text, NULL);
}

static GtkWidget *bar_button(GtkWidget *bar, const char *label)
{
    GtkWidget *button = gtk_button_new_with_label(label);

    gtk_box_pack_start(GTK_BOX(bar), button, FALSE, FALSE, 0);
    return button;
}

int main(int argc, char **argv)
{
    static const struct {
        const char *ar, *en;
        const char *const *names;
    } groups[] = {
        { "الإنترنت", "Internet", INTERNET }, { "المكتب", "Office", OFFICE },
        { "الصور والفيديو", "Media", MEDIA }, { "أدوات", "Tools", TOOLS },
    };
    GtkWidget *window, *box, *bar, *scroll, *button;
    guint64 socket = 0;

    for (int i = 1; i + 1 < argc; i++)
        if (strcmp(argv[i], "--socket") == 0)
            socket = g_ascii_strtoull(argv[i + 1], NULL, 10);
    if (!gtk_init_check(&argc, &argv))
        return 1;
    ui.arabic = nema_lang_is_arabic();
    ui.pm = nema_manager("/etc/os-release");
    if (socket != 0) {
        window = gtk_plug_new((Window)socket);
    } else {
        window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
        gtk_window_set_title(GTK_WINDOW(window), t("مركز البرامج", "Software"));
        gtk_window_set_default_size(GTK_WINDOW(window), 750, 550);
    }
    box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(box), 12);
    gtk_container_add(GTK_CONTAINER(window), box);
    ui.search = gtk_search_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(ui.search),
                                   t("ابحث عن برنامج ثم اضغط Enter", "Search for a program, then press Enter"));
    gtk_box_pack_start(GTK_BOX(box), ui.search, FALSE, FALSE, 0);
    bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
    ui.listing = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(ui.listing), GTK_SELECTION_NONE);
    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_container_add(GTK_CONTAINER(scroll), ui.listing);
    gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
    ui.status = gtk_label_new(NULL);
    gtk_label_set_xalign(GTK_LABEL(ui.status), 0);
    gtk_label_set_line_wrap(GTK_LABEL(ui.status), TRUE);
    gtk_label_set_selectable(GTK_LABEL(ui.status), TRUE);
    gtk_box_pack_start(GTK_BOX(box), ui.status, FALSE, FALSE, 0);
    for (gsize i = 0; i < G_N_ELEMENTS(groups); i++) {
        button = bar_button(bar, t(groups[i].ar, groups[i].en));
        g_object_set_data(G_OBJECT(button), "names", (gpointer)(uintptr_t)groups[i].names);
        g_signal_connect(button, "clicked", G_CALLBACK(featured), NULL);
    }
    g_signal_connect(bar_button(bar, t("المثبّت", "Installed")), "clicked", G_CALLBACK(installed), NULL);
    g_signal_connect(bar_button(bar, t("التحديثات", "Updates")), "clicked", G_CALLBACK(updates), NULL);
    g_signal_connect(ui.search, "activate", G_CALLBACK(searched), NULL);
    g_signal_connect(window, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    gtk_widget_show_all(window);
    show(NEMA_FIND_FEATURED, NULL, INTERNET);
    gtk_main();
    return 0;
}
