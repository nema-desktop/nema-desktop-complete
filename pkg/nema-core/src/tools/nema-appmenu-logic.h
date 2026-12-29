/* The "Applications" menu of the classic IceWM menu, made from .desktop files. */
#ifndef NEMA_APPMENU_LOGIC_H
#define NEMA_APPMENU_LOGIC_H

#include <glib.h>

/* IceWM menu syntax, one submenu per category. Reads the XDG_* and language
 * variables from the environment. Caller frees. */
char *nema_appmenu_build(void);

#endif
