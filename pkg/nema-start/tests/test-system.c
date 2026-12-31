#include "system.h"
#include <string.h>
#include <unistd.h>

static gboolean all(const char *p) { (void)p; return TRUE; }
static gboolean only_systemctl(const char *p) { return !strcmp(p, "systemctl"); }

static void power(void)
{
    g_unsetenv("XDG_SESSION_ID");
    g_autoptr(GPtrArray) a = power_plan("logout", all);
    for (guint i = 0; i < a->len; i++)
        g_assert_cmpstr(((char **)a->pdata[i])[1], !=, "terminate-session");
    g_setenv("XDG_SESSION_ID", "7", TRUE);
    g_autoptr(GPtrArray) b = power_plan("logout", all);
    g_assert_cmpuint(b->len, ==, a->len + 1);
    g_autoptr(GPtrArray) c = power_plan("reboot", only_systemctl);
    g_assert_cmpuint(c->len, ==, 1);
    g_assert_true(power_needs_confirm("poweroff"));
    g_assert_false(power_needs_confirm("lock"));
    g_autofree char *m = power_explain("Interactive authentication required.\nmore");
    g_assert_nonnull(strstr(m, "polkit"));
    g_assert_null(strstr(m, "more"));
    g_autofree char *n = power_explain("");
    g_assert_cmpstr(n, ==, "The command failed.");
}

static void texts(void)
{
    g_setenv("LC_ALL", "ar_EG.UTF-8", TRUE);
    g_assert_cmpstr(start_tr("lock"), ==, "قفل الشاشة");
    g_setenv("LC_ALL", "en_US.UTF-8", TRUE);
    g_assert_cmpstr(start_tr("lock"), ==, "Lock");
    g_assert_cmpstr(start_tr("unknown"), ==, "unknown");
}

static void ipc(void)
{
    g_autofree char *dir = g_dir_make_tmp("ipc-XXXXXX", NULL);
    g_setenv("XDG_RUNTIME_DIR", dir, TRUE);
    g_assert_cmpint(ipc_send("--show"), ==, IPC_NONE);
    int lock = ipc_acquire_lock();
    g_assert_cmpint(lock, >=, 0);
    g_assert_cmpint(ipc_acquire_lock(), ==, -1);
    close(lock);
    g_assert_true(ipc_is_command("--toggle"));
    g_assert_false(ipc_is_command("--bad"));
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/power", power);
    g_test_add_func("/texts", texts);
    g_test_add_func("/ipc", ipc);
    return g_test_run();
}
