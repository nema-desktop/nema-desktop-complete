/* Look shared by the small windows (power dialog, on-screen indicator). */
#ifndef NEMA_PALETTE_H
#define NEMA_PALETTE_H

typedef struct {
    const char *bg, *panel, *fg, *muted, *accent, *hover, *danger, *border;
} NemaPalette;

/* Light when <conf>/theme-mode says "light", else dark. */
const NemaPalette *nema_palette(void);

#endif
