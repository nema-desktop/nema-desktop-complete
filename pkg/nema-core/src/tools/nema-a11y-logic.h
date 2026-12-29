#ifndef NEMA_A11Y_LOGIC_H
#define NEMA_A11Y_LOGIC_H

#include <glib.h>

typedef struct {
    const char *key, *on, *off;
} A11ySetting;

typedef struct {
    const char *ar, *en;
    A11ySetting settings[2]; /* an unused slot has key == NULL */
} A11ySwitch;

#define A11Y_SWITCHES 3
extern const A11ySwitch nema_a11y_switches[A11Y_SWITCHES];

/* nemactl may print 1.3 as 1.30. */
gboolean nema_a11y_same(const char *current, const char *wanted);

#endif
