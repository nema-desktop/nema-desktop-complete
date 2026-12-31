#include "nema-taskmgr-logic.h"

#include <stdint.h>
#include <errno.h>
#include <pwd.h>
#include <signal.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

void nema_process_free(gpointer data)
{
    NemaProcess *p = data;

    if (p == NULL)
        return;
    g_free(p->name);
    g_free(p->user);
    g_free(p);
}

NemaProcess *nema_process_read(const char *proc, int pid)
{
    g_autofree char *base = g_strdup_printf("%s/%d", proc, pid);
    g_autofree char *stat_path = g_build_filename(base, "stat", NULL);
    g_autofree char *cmd_path = g_build_filename(base, "cmdline", NULL);
    g_autofree char *text = NULL, *name = NULL, *cmdline = NULL;
    g_auto(GStrv) fields = NULL;
    const char *open, *close;
    struct stat st;
    struct passwd *who;
    NemaProcess *p;
    gsize size = 0;

    if (!g_file_get_contents(stat_path, &text, NULL, NULL) || stat(base, &st) != 0)
        return NULL;
    open = strchr(text, '(');
    close = strrchr(text, ')'); /* the name may contain spaces and parentheses */
    if (open == NULL || close == NULL || close < open || close[1] == '\0')
        return NULL;
    name = g_utf8_make_valid(open + 1, close - open - 1);
    fields = g_strsplit(g_strchug((char *)(uintptr_t)(close + 2)), " ", -1);
    if (g_strv_length(fields) < 22)
        return NULL;
    /* the kernel cuts names at 15 characters */
    if (g_utf8_strlen(name, -1) >= 15 && g_file_get_contents(cmd_path, &cmdline, &size, NULL) && size > 0
        && *cmdline != '\0') {
        g_autofree char *valid = g_utf8_make_valid(cmdline, -1);
        const char *slash = strrchr(valid, '/');
        const char *tail = slash != NULL ? slash + 1 : valid;

        if (*tail != '\0') {
            g_free(name);
            name = g_strdup(tail);
        }
    }
    p = g_new0(NemaProcess, 1);
    p->pid = pid;
    p->uid = st.st_uid;
    p->name = g_steal_pointer(&name);
    who = getpwuid(st.st_uid);
    p->user = who != NULL ? g_strdup(who->pw_name) : g_strdup_printf("%u", (unsigned)st.st_uid);
    p->ticks = g_ascii_strtoull(fields[11], NULL, 10) + g_ascii_strtoull(fields[12], NULL, 10);
    p->rss = g_ascii_strtoll(fields[21], NULL, 10) * sysconf(_SC_PAGE_SIZE);
    return p;
}

GHashTable *nema_processes_read(const char *proc)
{
    GHashTable *out = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, nema_process_free);
    g_autoptr(GDir) dir = g_dir_open(proc, 0, NULL);
    const char *name;

    while (dir != NULL && (name = g_dir_read_name(dir)) != NULL) {
        NemaProcess *p;

        if (name[strspn(name, "0123456789")] != '\0')
            continue;
        p = nema_process_read(proc, (int)g_ascii_strtoll(name, NULL, 10));
        if (p != NULL)
            g_hash_table_insert(out, GINT_TO_POINTER(p->pid), p);
    }
    return out;
}

double nema_cpu_percent(const NemaProcess *before, const NemaProcess *now, double seconds)
{
    double percent;

    if (before == NULL || seconds <= 0)
        return 0;
    percent = ((double)now->ticks - (double)before->ticks) / (seconds * (double)sysconf(_SC_CLK_TCK)) * 100.0;
    return MAX(0.0, percent);
}

void nema_cpu_times(const char *proc, guint64 *busy, guint64 *total)
{
    g_autofree char *path = g_build_filename(proc, "stat", NULL);
    g_autofree char *text = NULL;
    g_auto(GStrv) words = NULL;
    guint64 sum = 0, idle = 0;
    int n = 0;

    *busy = *total = 0;
    if (!g_file_get_contents(path, &text, NULL, NULL))
        return;
    text[strcspn(text, "\n")] = '\0';
    words = g_strsplit(text, " ", -1);
    for (gsize i = 1; words[i] != NULL; i++) {
        guint64 v;

        if (*words[i] == '\0')
            continue;
        v = g_ascii_strtoull(words[i], NULL, 10);
        sum += v;
        if (n == 3 || n == 4) /* idle and iowait */
            idle += v;
        n++;
    }
    if (n < 4)
        return;
    *busy = sum - idle;
    *total = sum;
}

void nema_memory(const char *proc, gint64 *used, gint64 *total)
{
    g_autofree char *path = g_build_filename(proc, "meminfo", NULL);
    g_autofree char *text = NULL;
    g_auto(GStrv) lines = NULL;
    gint64 available = -1, free_memory = 0;

    *used = *total = 0;
    if (!g_file_get_contents(path, &text, NULL, NULL))
        return;
    lines = g_strsplit(text, "\n", -1);
    for (gsize i = 0; lines[i] != NULL; i++) {
        char *colon = strchr(lines[i], ':');
        gint64 bytes;

        if (colon == NULL)
            continue;
        *colon = '\0';
        bytes = g_ascii_strtoll(colon + 1, NULL, 10) * 1024;
        if (strcmp(lines[i], "MemTotal") == 0)
            *total = bytes;
        else if (strcmp(lines[i], "MemAvailable") == 0)
            available = bytes;
        else if (strcmp(lines[i], "MemFree") == 0)
            free_memory = bytes;
    }
    *used = MAX(0, *total - (available >= 0 ? available : free_memory));
}

char *nema_human(gint64 bytes)
{
    if (bytes >= 1 << 30)
        return g_strdup_printf("%.1f GB", (double)bytes / (1 << 30));
    if (bytes >= 1 << 20)
        return g_strdup_printf("%.1f MB", (double)bytes / (1 << 20));
    if (bytes >= 1 << 10)
        return g_strdup_printf("%.1f KB", (double)bytes / (1 << 10));
    return g_strdup_printf("%" G_GINT64_FORMAT " B", bytes);
}

gboolean nema_terminate(int pid, gboolean force, GError **error)
{
    /* 0 and negative numbers would signal whole groups of processes */
    if (pid <= 1 || pid == (int)getpid()) {
        g_set_error_literal(error, G_FILE_ERROR, G_FILE_ERROR_PERM, "This process cannot be ended.");
        return FALSE;
    }
    if (kill(pid, force ? SIGKILL : SIGTERM) != 0) {
        g_set_error_literal(error, G_FILE_ERROR, g_file_error_from_errno(errno), g_strerror(errno));
        return FALSE;
    }
    return TRUE;
}
