#include "system.h"
#include <errno.h>
#include <fcntl.h>
#include <glib/gstdio.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

char *ipc_runtime_dir(void)
{
    const char *base = g_getenv("XDG_RUNTIME_DIR");
    struct stat st;

    if (base && g_file_test(base, G_FILE_TEST_IS_DIR) && g_access(base, W_OK) == 0)
        return g_strdup(base);
    char *path = g_strdup_printf("/tmp/nema-start-%u", (unsigned)getuid());
    if ((mkdir(path, 0700) != 0 && errno != EEXIST) || lstat(path, &st) != 0 || !S_ISDIR(st.st_mode)
        || st.st_uid != getuid() || chmod(path, 0700) != 0) {
        g_free(path);
        return NULL;
    }
    return path;
}

char *ipc_path(const char *suffix)
{
    g_autofree char *dir = ipc_runtime_dir();
    g_autofree char *name = g_strdup_printf("nema-start-%u.%s", (unsigned)getuid(), suffix);
    return dir ? g_build_filename(dir, name, NULL) : NULL;
}

gboolean ipc_is_command(const char *cmd)
{
    static const char *const commands[] = { "--toggle", "--show", "--hide", "--daemon", "--quit", NULL };
    return g_strv_contains(commands, cmd);
}

IpcResult ipc_send(const char *cmd)
{
    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    struct timeval timeout = { 1, 0 };
    g_autofree char *path = ipc_path("sock");
    g_autofree char *line = g_strconcat(cmd, "\n", NULL);
    IpcResult result = IPC_NONE;
    char reply[16] = "";

    if (!path || strlen(path) >= sizeof addr.sun_path) return IPC_NONE;
    strcpy(addr.sun_path, path);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return IPC_NONE;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);
    if (connect(fd, (struct sockaddr *)&addr, sizeof addr) == 0
        && send(fd, line, strlen(line), MSG_NOSIGNAL) > 0) {
        ssize_t n = recv(fd, reply, sizeof reply - 1, 0);
        result = n >= 2 && strncmp(reply, "ok", 2) == 0 ? IPC_OK : IPC_HUNG;
    } else if (errno == EAGAIN)
        result = IPC_HUNG;
    close(fd);
    return result;
}

int ipc_acquire_lock(void)
{
    g_autofree char *path = ipc_path("lock");
    int fd = path ? open(path, O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600) : -1;

    if (fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

void ipc_write_pid(void)
{
    g_autofree char *path = ipc_path("pid");
    g_autofree char *pid = g_strdup_printf("%d", (int)getpid());
    if (path) g_file_set_contents(path, pid, -1, NULL);
}

void ipc_remove_files(void)
{
    g_autofree char *sock = ipc_path("sock");
    g_autofree char *pid = ipc_path("pid");
    if (sock) g_unlink(sock);
    if (pid) g_unlink(pid);
}

void ipc_kill_hung(void)
{
    g_autofree char *path = ipc_path("pid");
    g_autofree char *text = NULL, *comm = NULL;

    if (path && g_file_get_contents(path, &text, NULL, NULL)) {
        int pid = atoi(text);
        g_autofree char *proc = g_strdup_printf("/proc/%d/comm", pid);
        if (pid > 1 && g_file_get_contents(proc, &comm, NULL, NULL) && g_str_has_prefix(comm, "nema-start"))
            kill(pid, SIGKILL);
    }
    ipc_remove_files();
}

void start_log(const char *format, ...)
{
    const char *cache = g_getenv("XDG_CACHE_HOME");
    g_autofree char *base = cache && *cache ? g_strdup(cache) : g_build_filename(g_get_home_dir(), ".cache", NULL);
    g_autofree char *dir = g_build_filename(base, "nema", NULL);
    g_autofree char *path = g_build_filename(dir, "start.log", NULL);
    struct stat st;
    char when[32];
    time_t now = time(NULL);
    va_list args;

    g_mkdir_with_parents(dir, 0700);
    if (stat(path, &st) == 0 && st.st_size > 200000) {
        g_autofree char *old = g_strconcat(path, ".old", NULL);
        g_rename(path, old);
    }
    FILE *f = fopen(path, "ae");
    if (!f) return;
    strftime(when, sizeof when, "%F %T", localtime(&now));
    fprintf(f, "%s ", when);
    va_start(args, format);
    vfprintf(f, format, args);
    va_end(args);
    fputc('\n', f);
    fclose(f);
}

gboolean start_has_program(const char *program)
{
    g_autofree char *path = g_find_program_in_path(program);
    return path != NULL;
}

/* words are separated by spaces; %u = user id, %s = session id */
static const char *const LOCK[] = { "nema-power lock", "xdg-screensaver lock", "nema-lock", "xsecurelock",
    "i3lock -c 233448", "slock", "xscreensaver-command -lock", "light-locker-command -l", "dm-tool lock",
    "loginctl lock-session", NULL };
static const char *const SUSPEND[] = { "nema-power suspend", "systemctl suspend", "loginctl suspend", NULL };
static const char *const LOGOUT[] = { "nema-session -y logout", "nema-launch --logout", "nema-power logout --yes",
    "loginctl terminate-session %s", "pkill -TERM -u %u -x icewm-session", NULL };
static const char *const REBOOT[] = { "systemctl reboot", "loginctl reboot", "nema-power reboot --yes", NULL };
static const char *const POWEROFF[] = { "systemctl poweroff", "loginctl poweroff", "nema-power poweroff --yes", NULL };

static const struct { const char *action; const char *const *commands; const char *hint; } ACTIONS[] = {
    { "lock", LOCK, "Install a screen locker, for example xsecurelock." },
    { "suspend", SUSPEND, "systemd (systemctl) is needed." },
    { "logout", LOGOUT, "nema-session or nema-launch is needed." },
    { "reboot", REBOOT, "systemd (systemctl) is needed." },
    { "poweroff", POWEROFF, "systemd (systemctl) is needed." },
};

GPtrArray *power_plan(const char *action, StartHas has)
{
    GPtrArray *plan = g_ptr_array_new_with_free_func((GDestroyNotify)g_strfreev);
    const char *sid = g_getenv("XDG_SESSION_ID");
    g_autofree char *uid = g_strdup_printf("%u", (unsigned)getuid());

    for (gsize a = 0; a < G_N_ELEMENTS(ACTIONS); a++) {
        if (strcmp(action, ACTIONS[a].action) != 0) continue;
        for (int i = 0; ACTIONS[a].commands[i]; i++) {
            char **argv = g_strsplit(ACTIONS[a].commands[i], " ", -1);
            gboolean usable = has(argv[0]);
            for (int w = 0; usable && argv[w]; w++) {
                const char *value = !strcmp(argv[w], "%u") ? uid : !strcmp(argv[w], "%s") ? sid : NULL;
                if (!strcmp(argv[w], "%s") && (!sid || !*sid)) usable = FALSE;
                else if (value) { g_free(argv[w]); argv[w] = g_strdup(value); }
            }
            if (usable) g_ptr_array_add(plan, argv);
            else g_strfreev(argv);
        }
    }
    return plan;
}

gboolean power_needs_confirm(const char *action)
{
    return !strcmp(action, "logout") || !strcmp(action, "reboot") || !strcmp(action, "poweroff");
}

char *power_missing_message(const char *action)
{
    for (gsize a = 0; a < G_N_ELEMENTS(ACTIONS); a++)
        if (!strcmp(action, ACTIONS[a].action))
            return g_strconcat("No command was found for this action. ", ACTIONS[a].hint, NULL);
    return g_strdup("No command was found for this action.");
}

char *power_explain(const char *errors)
{
    g_autofree char *text = g_strstrip(g_utf8_make_valid(errors ? errors : "", -1));
    g_autofree char *low = g_ascii_strdown(text, -1);
    const char *reason = "The command failed.";

    if (strstr(low, "authentication") || strstr(low, "polkit") || strstr(low, "not authorized")
        || strstr(low, "access denied") || strstr(low, "permission denied"))
        reason = "You are not allowed to do this from this session. Most often no authentication agent is "
                 "running: start polkit-gnome (polkit-gnome-authentication-agent-1) and try again.";
    else if (strstr(low, "no such file") || strstr(low, "not found"))
        reason = "A required program is missing.";
    text[strcspn(text, "\r\n")] = '\0';
    g_autofree char *cut = g_utf8_substring(text, 0, MIN(g_utf8_strlen(text, -1), 160));
    return *cut ? g_strconcat(reason, "\n\n", cut, NULL) : g_strdup(reason);
}

static const char *const TEXT[][3] = {
    { "title", "Nema Start", "Nema Start" },
    { "search", "Search apps, or type a command or a sum", "ابحث في التطبيقات، أو اكتب أمراً أو عملية حسابية" },
    { "fav", "Favorites", "المفضلة" }, { "recent", "Recent", "الأخيرة" }, { "all", "All apps", "كل التطبيقات" },
    { "Multimedia", "Multimedia", "الوسائط" }, { "Development", "Development", "البرمجة" },
    { "Education", "Education", "التعليم" }, { "Games", "Games", "الألعاب" }, { "Graphics", "Graphics", "الرسوميات" },
    { "Internet", "Internet", "الإنترنت" }, { "Office", "Office", "المكتب" }, { "Science", "Science", "العلوم" },
    { "Settings", "Settings", "الإعدادات" }, { "System", "System", "النظام" }, { "Utilities", "Utilities", "الأدوات" },
    { "Other", "Other", "أخرى" },
    { "no_fav", "No favorites yet\nRight-click an app to add it",
      "لا توجد مفضلة بعد\nاضغط بزر الفأرة الأيمن على تطبيق لإضافته" },
    { "no_recent", "Nothing here yet\nApps you open will appear here",
      "لا شيء هنا بعد\nالتطبيقات التي تفتحها ستظهر هنا" },
    { "run", "Run: ", "تشغيل: " }, { "copy", "Press Enter to copy the result", "اضغط Enter لنسخ النتيجة" },
    { "admin", "Run as administrator", "تشغيل كمسؤول" }, { "add_fav", "Add to favorites", "إضافة إلى المفضلة" },
    { "del_fav", "Remove from favorites", "إزالة من المفضلة" }, { "lock", "Lock", "قفل الشاشة" },
    { "logout", "Log out", "تسجيل الخروج" }, { "suspend", "Suspend", "سكون" },
    { "reboot", "Restart", "إعادة التشغيل" }, { "poweroff", "Shut down", "إيقاف التشغيل" },
    { "cancel", "Cancel", "إلغاء" }, { "power_failed", "Could not run: %s", "تعذّر التنفيذ: %s" },
};

gboolean start_is_arabic(void)
{
    static const char *const vars[] = { "LC_ALL", "LC_MESSAGES", "LANG" };
    for (gsize i = 0; i < G_N_ELEMENTS(vars); i++) {
        const char *v = g_getenv(vars[i]);
        if (v && *v) return g_str_has_prefix(v, "ar");
    }
    return FALSE;
}

const char *start_tr(const char *key)
{
    for (gsize i = 0; i < G_N_ELEMENTS(TEXT); i++)
        if (!strcmp(TEXT[i][0], key))
            return TEXT[i][start_is_arabic() ? 2 : 1];
    return key;
}
