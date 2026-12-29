/* nema-kbd: show or switch the keyboard layout (XKB group) without any other tool. */
#include "nema-common.h"

#include <X11/XKBlib.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char USAGE[] =
    "nema-kbd: show or switch the keyboard layout (XKB group) without any other tool.\n\n"
    "Usage: nema-kbd [status | next | prev | set N]      (N starts at 0)\n";

/* Names of the layout groups, e.g. "English (US)", "Arabic". */
static GPtrArray *group_names(void)
{
    GPtrArray *names = g_ptr_array_new_with_free_func(g_free);
    const char *display = g_getenv("DISPLAY");
    const char *xkbcomp[] = { "xkbcomp", "-xkb", display != NULL ? display : ":0", "-", NULL };
    const char *query[] = { "setxkbmap", "-query", NULL };
    g_autofree char *dump = NULL;
    g_autofree char *answer = NULL;
    g_autoptr(GRegex) name = g_regex_new("name\\[[Gg]roup\\d\\]\\s*=\\s*\"([^\"]*)\"", 0, 0, NULL);
    g_autoptr(GRegex) layout = g_regex_new("layout:\\s*(\\S+)", 0, 0, NULL);
    g_autoptr(GMatchInfo) match = NULL;
    g_autoptr(GMatchInfo) layout_match = NULL;

    (void)nema_run(xkbcomp, 5, FALSE, &dump, NULL);
    g_regex_match(name, dump, 0, &match);
    while (g_match_info_matches(match)) {
        g_ptr_array_add(names, g_match_info_fetch(match, 1));
        g_match_info_next(match, NULL);
    }
    if (names->len > 0)
        return names;
    (void)nema_run(query, 5, FALSE, &answer, NULL);
    if (g_regex_match(layout, answer, 0, &layout_match)) {
        g_autofree char *list = g_match_info_fetch(layout_match, 1);
        g_auto(GStrv) parts = g_strsplit(list, ",", -1);

        for (char **p = parts; *p != NULL; p++)
            g_ptr_array_add(names, g_strdup(*p));
    }
    return names;
}

static gboolean parse_number(const char *s, long *value)
{
    char *end = NULL;

    if (s == NULL)
        return FALSE;
    errno = 0;
    *value = strtol(s, &end, 10);
    if (end == s || errno != 0)
        return FALSE;
    while (g_ascii_isspace(*end))
        end++;
    return *end == '\0';
}

static int run(Display *dpy, const char *action, const char *argument)
{
    XkbStateRec state;
    g_autoptr(GPtrArray) names = NULL;
    long current, count, target;

    memset(&state, 0, sizeof state);
    XkbGetState(dpy, XkbUseCoreKbd, &state);
    current = state.group;
    names = group_names();
    count = MAX((long)names->len, 1);
    if (strcmp(action, "status") == 0) {
        if (current < (long)names->len)
            printf("%ld %s (%ld layouts)\n", current,
                   (const char *)g_ptr_array_index(names, (guint)current), count);
        else
            printf("%ld %ld (%ld layouts)\n", current, current, count);
        return 0;
    }
    if (count < 2) {
        fputs("nema-kbd: only one keyboard layout is configured\n", stderr);
        return 1;
    }
    if (strcmp(action, "next") == 0) {
        target = (current + 1) % count;
    } else if (strcmp(action, "prev") == 0) {
        target = (current + count - 1) % count;
    } else if (!parse_number(argument, &target)) {
        fprintf(stderr, "nema-kbd: not a number: %s\n", argument);
        return 1;
    } else if (target < 0 || target >= count) {
        fprintf(stderr, "nema-kbd: layout %ld does not exist\n", target);
        return 1;
    }
    XkbLockGroup(dpy, XkbUseCoreKbd, (unsigned int)target);
    XSync(dpy, False);
    return 0;
}

int main(int argc, char **argv)
{
    const char *action = argc > 1 ? argv[1] : "status";
    Display *dpy;
    int status;

    if ((strcmp(action, "status") != 0 && strcmp(action, "next") != 0 &&
         strcmp(action, "prev") != 0 && strcmp(action, "set") != 0) ||
        (strcmp(action, "set") == 0 && argc != 3)) {
        fputs(USAGE, stderr);
        return 2;
    }
    dpy = XOpenDisplay(NULL);
    if (dpy == NULL) {
        fputs("nema-kbd: cannot open the display\n", stderr);
        return 1;
    }
    status = run(dpy, action, argc > 2 ? argv[2] : NULL);
    XCloseDisplay(dpy);
    return status;
}
