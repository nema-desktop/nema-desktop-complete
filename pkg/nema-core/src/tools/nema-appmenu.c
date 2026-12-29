/* nema-appmenu: prints the "Applications" menu for IceWM.
 * Used as:  menuprog "Applications" applications-other nema-appmenu */
#include "nema-appmenu-logic.h"

#include <stdio.h>

int main(void)
{
    g_autofree char *menu = nema_appmenu_build();

    return fputs(menu, stdout) == EOF || fflush(stdout) != 0 ? 1 : 0;
}
