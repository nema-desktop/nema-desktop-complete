#include "sys.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* ---- tiny size-limited log in ~/.cache/nema/start.log; never fails ---- */
#define MAX_LOG_BYTES 200000

void start_log(const char *format, ...)
{
    const char *base = g_getenv("XDG_CACHE_HOME");
    g_autofree char *dir = base && *base ? g_build_filename(base, "nema", NULL)
                                         : g_build_filename(g_get_home_dir(), ".cache", "nema", NULL);
    g_autofree char *path = g_build_filename(dir, "start.log", NULL);
    struct stat st;
    char when[32] = "";
    time_t now = time(NULL);
    va_list args;

    g_mkdir_with_parents(dir, 0755);
    if (stat(path, &st) == 0 && st.st_size > MAX_LOG_BYTES) {
        g_autofree char *old = g_strconcat(path, ".old", NULL);
        rename(path, old);
    }
    FILE *f = fopen(path, "ae");
    if (!f) return;
    va_start(args, format);
    g_autofree char *message = g_strdup_vprintf(format, args);
    va_end(args);
    strftime(when, sizeof when, "%F %T", localtime(&now));
    fprintf(f, "%s %s\n", when, message);
    fclose(f);
}

/* ---- control socket, lock and pid files ---- */
char *ipc_runtime_dir(void)
{
    const char *base = g_getenv("XDG_RUNTIME_DIR");

    if (base && *base && g_file_test(base, G_FILE_TEST_IS_DIR) && access(base, W_OK) == 0)
        return g_strdup(base);
    g_autofree char *path = g_strdup_printf("/tmp/nema-start-%u", (unsigned)getuid());
    struct stat st;
    if (mkdir(path, 0700) != 0 && errno != EEXIST) return NULL;
    if (lstat(path, &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != getuid()) return NULL;
    chmod(path, 0700);
    return g_steal_pointer(&path);
}

char *ipc_path(const char *suffix)
{
    g_autofree char *dir = ipc_runtime_dir();

    if (!dir) return NULL;
    return g_strdup_printf("%s/nema-start-%u.%s", dir, (unsigned)getuid(), suffix);
}

static gboolean address(struct sockaddr_un *a)
{
    g_autofree char *path = ipc_path("sock");

    memset(a, 0, sizeof *a);
    a->sun_family = AF_UNIX;
    if (!path || strlen(path) >= sizeof a->sun_path) return FALSE;
    strcpy(a->sun_path, path);
    return TRUE;
}

static void set_timeout(int fd, int ms)
{
    struct timeval tv = { ms / 1000, (ms % 1000) * 1000 };

    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
}

IpcResult ipc_send(const char *cmd, int timeout_ms)
{
    struct sockaddr_un a;
    IpcResult result = IPC_NONE;
    char reply[16];
    int fd;

    if (!address(&a) || (fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0)) < 0) return IPC_NONE;
    set_timeout(fd, timeout_ms);
    g_autofree char *line = g_strconcat(cmd, "\n", NULL);
    if (connect(fd, (struct sockaddr *)&a, sizeof a) != 0 || send(fd, line, strlen(line), MSG_NOSIGNAL) < 0)
        result = (errno == EAGAIN || errno == EWOULDBLOCK) ? IPC_HUNG : IPC_NONE;
    else {
        ssize_t n = recv(fd, reply, sizeof reply, 0);
        if (n >= 2 && !memcmp(reply, "ok", 2)) result = IPC_OK;
        else if (n >= 0 || errno == EAGAIN || errno == EWOULDBLOCK) result = IPC_HUNG;
    }
    close(fd);
    return result;
}

int ipc_acquire_lock(void)
{
    g_autofree char *path = ipc_path("lock");
    int fd;

    if (!path || (fd = open(path, O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600)) < 0) return -1;
    if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

int ipc_listen(void)
{
    struct sockaddr_un a;
    int fd;

    if (!address(&a)) return -1;
    unlink(a.sun_path); /* we hold the lock: it is stale */
    fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) return -1;
    if (bind(fd, (struct sockaddr *)&a, sizeof a) != 0 || chmod(a.sun_path, 0600) != 0 || listen(fd, 8) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

void ipc_write_pid(void)
{
    g_autofree char *path = ipc_path("pid");
    FILE *f = path ? fopen(path, "we") : NULL;

    if (!f) return;
    fprintf(f, "%ld", (long)getpid());
    fclose(f);
}

void ipc_remove_runtime_files(void)
{
    g_autofree char *sock = ipc_path("sock");
    g_autofree char *pid = ipc_path("pid");

    if (sock) unlink(sock);
    if (pid) unlink(pid);
}

/* kill a Nema Start that holds the lock but no longer answers */
gboolean ipc_kill_hung(void)
{
    g_autofree char *path = ipc_path("pid");
    g_autofree char *text = NULL;
    g_autofree char *comm = NULL;
    gboolean killed = FALSE;
    gint64 pid;

    if (path && g_file_get_contents(path, &text, NULL, NULL)
        && g_ascii_string_to_signed(g_strstrip(text), 10, 2, G_MAXINT, &pid, NULL)) {
        g_autofree char *proc = g_strdup_printf("/proc/%" G_GINT64_FORMAT "/comm", pid);
        if (g_file_get_contents(proc, &comm, NULL, NULL) && g_str_has_prefix(comm, "nema-start"))
            killed = kill((pid_t)pid, SIGKILL) == 0;
    }
    ipc_remove_runtime_files();
    return killed;
}

/* ---- power actions ---- */
static void add(GPtrArray *a, const char *first, ...)
{
    GPtrArray *cmd = g_ptr_array_new();
    va_list args;

    va_start(args, first);
    for (const char *s = first; s; s = va_arg(args, const char *))
        g_ptr_array_add(cmd, g_strdup(s));
    va_end(args);
    g_ptr_array_add(cmd, NULL);
    g_ptr_array_add(a, g_ptr_array_free(cmd, FALSE));
}

GPtrArray *power_candidates(const char *action)
{
    GPtrArray *a = g_ptr_array_new_with_free_func((GDestroyNotify)g_strfreev);

    if (!strcmp(action, "lock")) {
        add(a, "nema-power", "lock", NULL);
        add(a, "xdg-screensaver", "lock", NULL);
        add(a, "nema-lock", NULL);
        add(a, "i3lock", "-c", "233448", NULL);
        add(a, "xsecurelock", NULL);
        add(a, "slock", NULL);
        add(a, "xscreensaver-command", "-lock", NULL);
        add(a, "light-locker-command", "-l", NULL);
        add(a, "dm-tool", "lock", NULL);
        add(a, "loginctl", "lock-session", NULL);
    } else if (!strcmp(action, "suspend")) {
        add(a, "nema-power", "suspend", NULL);
        add(a, "systemctl", "suspend", NULL);
        add(a, "loginctl", "suspend", NULL);
    } else if (!strcmp(action, "logout")) {
        /* the session knows best how to end itself; the rest are generic fallbacks */
        const char *sid = g_getenv("XDG_SESSION_ID");
        g_autofree char *uid = g_strdup_printf("%u", (unsigned)getuid());
        add(a, "nema-session", "-y", "logout", NULL);
        add(a, "nema-launch", "--logout", NULL);
        add(a, "nema-power", "logout", "--yes", NULL);
        if (sid && *sid) add(a, "loginctl", "terminate-session", sid, NULL);
        add(a, "pkill", "-TERM", "-u", uid, "-x", "icewm-session", NULL);
    } else if (!strcmp(action, "reboot") || !strcmp(action, "poweroff")) {
        add(a, "systemctl", action, NULL);
        add(a, "loginctl", action, NULL);
        add(a, "nema-power", action, "--yes", NULL);
    }
    return a;
}

GPtrArray *power_plan(const char *action)
{
    GPtrArray *a = power_candidates(action);

    for (guint i = 0; i < a->len;) {
        char **cmd = a->pdata[i];
        g_autofree char *found = g_find_program_in_path(cmd[0]);
        if (found) i++;
        else g_ptr_array_remove_index(a, i);
    }
    return a;
}

gboolean power_needs_confirm(const char *action)
{
    return !strcmp(action, "logout") || !strcmp(action, "reboot") || !strcmp(action, "poweroff");
}

const char *power_missing_message(const char *action)
{
    if (!strcmp(action, "lock"))
        return "No command was found for this action. Install a screen locker, for example i3lock.";
    if (!strcmp(action, "logout"))
        return "No command was found for this action. nema-session or nema-launch is needed.";
    return "No command was found for this action. systemd (systemctl) is needed.";
}

char *power_explain(const char *action, const GPtrArray *errors)
{
    GString *joined = g_string_new(NULL);
    const char *reason = "The command failed.";

    (void)action;

    for (guint i = 0; errors && i < errors->len; i++) {
        if (i) g_string_append_c(joined, ' ');
        g_string_append(joined, errors->pdata[i]);
    }
    g_autofree char *text = g_string_free(joined, FALSE);
    g_strstrip(text);
    g_autofree char *low = g_ascii_strdown(text, -1);
    if (strstr(low, "authentication") || strstr(low, "polkit") || strstr(low, "not authorized")
        || strstr(low, "access denied") || strstr(low, "permission denied"))
        reason = "You are not allowed to do this from this session. Most often no "
                 "authentication agent is running: start polkit-gnome "
                 "(polkit-gnome-authentication-agent-1) and try again.";
    else if (strstr(low, "no such file") || strstr(low, "not found"))
        reason = "A required program is missing.";
    if (!*text) return g_strdup(reason);
    text[strcspn(text, "\r\n")] = '\0';
    g_autofree char *valid = g_utf8_make_valid(text, -1);
    g_autofree char *detail = g_utf8_substring(valid, 0, MIN(160, g_utf8_strlen(valid, -1)));
    return g_strconcat(reason, "\n\n", detail, NULL);
}

typedef struct {
    char *action;
    GPtrArray *commands, *errors;
    int grace, waited, err_fd;
    GPid pid;
    void (*on_fail)(const char *, const char *, gpointer);
    void (*on_done)(gpointer);
    gpointer data;
} Job;

static void job_next(Job *job);

static void job_end(Job *job)
{
    job->on_done(job->data);
    g_free(job->action);
    g_ptr_array_unref(job->commands);
    g_ptr_array_unref(job->errors);
    g_free(job);
}

static void new_session(gpointer data)
{
    (void)data;
    setsid();
}

static void reap(GPid pid, gint status, gpointer data)
{
    (void)status; (void)data;
    g_spawn_close_pid(pid);
}

static gboolean job_poll(gpointer data)
{
    Job *job = data;
    int status = 0;
    pid_t r = waitpid(job->pid, &status, WNOHANG);

    if (r == 0) {
        job->waited += 50;
        if (job->waited < job->grace) return G_SOURCE_CONTINUE;
        close(job->err_fd);
        g_child_watch_add(job->pid, reap, NULL); /* it is running: that is success */
        job_end(job);
        return G_SOURCE_REMOVE;
    }
    int code = r < 0 ? 1 : WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    if (code == 0) {
        close(job->err_fd);
        job_end(job);
        return G_SOURCE_REMOVE;
    }
    char buffer[4096];
    ssize_t n = pread(job->err_fd, buffer, sizeof buffer - 1, 0);
    close(job->err_fd);
    buffer[n > 0 ? n : 0] = '\0';
    char *error = n > 0 ? g_utf8_make_valid(buffer, -1) : g_strdup_printf("exit status %d", code);
    g_ptr_array_add(job->errors, error);
    start_log("power %s failed (%d): %.200s", job->action, code, error);
    job_next(job);
    return G_SOURCE_REMOVE;
}

static void job_next(Job *job)
{
    while (job->commands->len) {
        g_autoptr(GError) error = NULL;
        char **argv = g_ptr_array_steal_index(job->commands, 0);
        g_autofree char *line = g_strjoinv(" ", argv);
        char *name = NULL;

        start_log("power %s: %s", job->action, line);
        /* stderr goes to a file, not a pipe: a long-running command (a screen locker)
         * must never get SIGPIPE when nobody reads it any more */
        job->err_fd = g_file_open_tmp("nema-start-XXXXXX", &name, &error);
        if (job->err_fd >= 0) {
            unlink(name);
            g_free(name);
            fcntl(job->err_fd, F_SETFD, FD_CLOEXEC);
            if (g_spawn_async_with_fds(NULL, argv, NULL,
                                       G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDOUT_TO_DEV_NULL,
                                       new_session, NULL, &job->pid, -1, -1, job->err_fd, &error)) {
                g_strfreev(argv);
                job->waited = 0;
                g_timeout_add(50, job_poll, job);
                return;
            }
            close(job->err_fd);
        }
        g_strfreev(argv);
        g_ptr_array_add(job->errors, g_strdup(error->message));
    }
    g_autofree char *message = power_explain(job->action, job->errors);
    job->on_fail(job->action, message, job->data); /* returns after the error dialog was closed */
    job_end(job);
}

void power_job_start(const char *action, GPtrArray *commands, int grace_ms,
                     void (*on_fail)(const char *, const char *, gpointer),
                     void (*on_done)(gpointer), gpointer data)
{
    Job *job = g_new0(Job, 1);

    job->action = g_strdup(action);
    job->commands = commands;
    job->errors = g_ptr_array_new_with_free_func(g_free);
    job->grace = grace_ms;
    job->on_fail = on_fail;
    job->on_done = on_done;
    job->data = data;
    job_next(job);
}
