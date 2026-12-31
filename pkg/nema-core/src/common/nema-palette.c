#include "nema-palette.h"
#include "nema-common.h"

#include <string.h>

static const NemaPalette DARK = { "#233448", "#2c4a66", "#F4F7FA", "#8FA3B5", "#58C2B2", "#3d6584", "#E5484D", "#3d5a78" };
static const NemaPalette LIGHT = { "#F4F7FA", "#FFFFFF", "#1B2A3A", "#5C7186", "#1F8F80", "#E1EAF2", "#C62F36", "#C9D6E2" };

const NemaPalette *nema_palette(void)
{
    g_autofree char *dir = nema_conf_dir();
    g_autofree char *path = g_build_filename(dir, "theme-mode", NULL);
    g_autofree char *mode = NULL;

    if (g_file_get_contents(path, &mode, NULL, NULL) && strcmp(g_strstrip(mode), "light") == 0)
        return &LIGHT;
    return &DARK;
}
