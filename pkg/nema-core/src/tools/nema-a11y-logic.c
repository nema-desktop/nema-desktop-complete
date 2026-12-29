#include "nema-a11y-logic.h"

#include <string.h>

const A11ySwitch nema_a11y_switches[A11Y_SWITCHES] = {
    { "نص كبير", "Large text", { { "appearance.font.scale", "1.3", "1.0" }, { NULL, NULL, NULL } } },
    { "تباين عال", "High contrast", { { "appearance.theme.gtk", "HighContrast", "Adwaita" },
                                      { "appearance.theme.icons", "HighContrast", "Adwaita" } } },
    { "مؤشر كبير", "Large pointer", { { "appearance.cursor.size", "48", "24" }, { NULL, NULL, NULL } } },
};

static gboolean number(const char *s, double *value)
{
    char *end = NULL;

    *value = g_ascii_strtod(s, &end);
    if (end == s)
        return FALSE;
    while (g_ascii_isspace(*end))
        end++;
    return *end == '\0';
}

gboolean nema_a11y_same(const char *current, const char *wanted)
{
    double a, b;

    if (number(current, &a) && number(wanted, &b))
        return a >= b && a <= b;
    return strcmp(current, wanted) == 0;
}
