/* nema-updates: tell the user when updates are waiting (checks every 6 hours; installs nothing). */
#include "nema-common.h"
#include "nema-distro.h"
#include "nema-updates.h"

#include <string.h>
#include <unistd.h>

static GPtrArray *pending(void)
{
    NemaManager pm = nema_manager("/etc/os-release");
    g_autofree char *out = NULL;
    GPtrArray *lines = NULL;
    int code = nema_run(nema_updates_argv(pm), 300, TRUE, &out, NULL);

    if (nema_parse_updates(pm, code, out, &lines) != 0)
        g_ptr_array_set_size(lines, 0);
    return lines;
}

static void show(const char *text, gboolean ar)
{
    g_autofree char *action = g_strconcat("open=", ar ? "فتح مركز البرامج" : "Open Software", NULL);
    const char *notify[] = { "notify-send", "-a", "Nema", "-i", "system-software-update",
                             "-w", "-A", action, "Nema", text, NULL };
    g_autofree char *out = NULL;
    g_autofree char *err = NULL;

    if (nema_run(notify, 600, FALSE, &out, &err) == 127) {
        g_printerr("nema-updates: notify-send: %s\n", err);
        return;
    }
    if (strcmp(g_strstrip(out), "open") == 0) {
        const char *software[] = { "nema-settings", "--page", "software", NULL };

        nema_spawn_detached(software);
    }
}

int main(void)
{
    g_autoptr(GHashTable) seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    gboolean ar = nema_lang_is_arabic();

    sleep(120); /* let the session and the network start */
    for (;;) {
        g_autoptr(GPtrArray) updates = pending();
        g_autofree char *text = nema_update_notice(updates, seen, ar);

        if (text != NULL) {
            g_hash_table_remove_all(seen);
            for (guint i = 0; i < updates->len; i++)
                g_hash_table_add(seen, g_strdup(g_ptr_array_index(updates, i)));
            show(text, ar);
        }
        sleep(6 * 3600);
    }
}
