/* nema-t: print a Nema string in the user's language (for shell scripts).
 * Usage: nema-t "English text" [args for %s ...]     Env: NEMA_LANG, LANG, NEMA_SHARE */
#include "nema-i18n.h"

#include <stdio.h>

int main(int argc, char **argv)
{
    g_autofree char *lang = NULL;
    g_autofree char *exe = NULL;
    g_autofree char *extra = NULL;
    g_autofree char *text = NULL;
    g_autofree char *formatted = NULL;

    if (argc < 2) {
        fputs("Usage: nema-t TEXT [ARGS...]\n", stderr);
        return 1;
    }
    /* Running from the source tree: <tree>/build/bin/nema-t -> <tree>/data */
    exe = g_file_read_link("/proc/self/exe", NULL);
    if (exe != NULL) {
        g_autofree char *dir = g_path_get_dirname(exe);

        extra = g_build_filename(dir, "..", "..", "data", NULL);
    }
    lang = nema_language();
    text = nema_translate(argv[1], lang, extra);
    if (argc > 2) {
        formatted = nema_format(text, (const char *const *)(argv + 2), (guint)(argc - 2));
        if (formatted == NULL) {
            fputs("nema-t: the arguments do not match the text\n", stderr);
            return 1;
        }
    }
    if (puts(formatted != NULL ? formatted : text) == EOF || fflush(stdout) != 0)
        return 1;
    return 0;
}
