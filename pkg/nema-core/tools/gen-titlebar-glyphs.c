/* Developer tool: regenerates the title bar button images (XPM) of the Nema IceWM themes
 * and the light variant of default.theme.
 *
 *   make glyphs        (writes into theme/)
 *
 * The images are OPAQUE on purpose: IceWM only delivers a click to a title bar button where
 * the image has a pixel. Each image is SIZE x (2*SIZE): the normal look on top, the pressed
 * look below (darker background, glyph moved 1 px down-right). Glyphs are anti-aliased with
 * 4x4 supersampling. Keep SIZE equal to TitleBarHeight, and the background colours equal to
 * ColorActiveTitleBar and ColorNormalTitleBar in theme/Nema/default.theme.
 */
#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define SIZE 28                 /* TitleBarHeight */
#define SS 4                    /* supersampling per axis */
#define CENTRE (SIZE / 2.0)
#define G 5.0                   /* half size of the glyph box */
#define W 0.75                  /* half stroke width */

typedef unsigned Rgb;           /* 0xRRGGBB: numeric order is the palette order */
typedef struct { double ax, ay, bx, by, w; } Seg;
typedef enum { CLOSE, MAXIMIZE, MINIMIZE, RESTORE, MENU_N, TILE } Kind;

static double seg_dist(double px, double py, const Seg *s)
{
    double dx = s->bx - s->ax, dy = s->by - s->ay;
    double t = ((px - s->ax) * dx + (py - s->ay) * dy) / (dx * dx + dy * dy);
    t = fmax(0.0, fmin(1.0, t));
    return hypot(px - (s->ax + t * dx), py - (s->ay + t * dy));
}

static bool any_seg(const Seg *s, size_t n, double x, double y)
{
    for (size_t i = 0; i < n; i++)
        if (seg_dist(x, y, &s[i]) <= s[i].w)
            return true;
    return false;
}

#define ANY(a) any_seg((a), sizeof(a) / sizeof((a)[0]), x, y)

static bool inside(Kind kind, double x, double y)
{
    const double c = CENTRE, lo = CENTRE - G + 0.5, hi = CENTRE + G - 0.5, n = 3.2;
    switch (kind) {
    case CLOSE: {
        const Seg s[] = { { lo, lo, hi, hi, 0.8 }, { hi, lo, lo, hi, 0.8 } };
        return ANY(s);
    }
    case MAXIMIZE: {
        const Seg s[] = { { lo, lo, hi, lo, W }, { hi, lo, hi, hi, W },
                          { hi, hi, lo, hi, W }, { lo, hi, lo, lo, W } };
        return ANY(s);
    }
    case MINIMIZE: {
        const Seg s[] = { { c - G + 0.25, c + 0.5, c + G - 0.25, c + 0.5, W } };
        return ANY(s);
    }
    case RESTORE: {
        const double x1 = c + G - 2.5, y0 = c - G + 2.5;
        const Seg s[] = { { c - G + 2.5, lo, hi, lo, W }, { hi, lo, hi, c + G - 2.5, W },
                          { lo, y0, x1, y0, W }, { x1, y0, x1, hi, W },
                          { x1, hi, lo, hi, W }, { lo, hi, lo, y0, W } };
        return ANY(s);
    }
    case MENU_N: {
        const Seg s[] = { { c - n, c + n, c - n, c - n, 0.9 }, { c + n, c + n, c + n, c - n, 0.9 },
                          { c - n, c - n, c + n, c + n, 0.9 } };
        return ANY(s);
    }
    case TILE: {
        const double half = 8.5, r = 3.0;
        double dx = fabs(x - c), dy = fabs(y - c);
        if (dx > half || dy > half)
            return false;
        if (dx > half - r && dy > half - r)
            return hypot(dx - (half - r), dy - (half - r)) <= r;
        return true;
    }
    }
    return false;
}

/* rint rounds halves to even */
static Rgb lerp(Rgb a, Rgb b, double t)
{
    Rgb out = 0;
    for (int shift = 16; shift >= 0; shift -= 8) {
        int x = (int)((a >> shift) & 0xFF), y = (int)((b >> shift) & 0xFF);
        out |= (Rgb)rint(x + (y - x) * t) << shift;
    }
    return out;
}

typedef struct { Kind kind; Rgb colour; } Layer;

static void frame(Rgb *px, Rgb bg, const Layer *layers, size_t n, double offset)
{
    for (int y = 0; y < SIZE; y++)
        for (int x = 0; x < SIZE; x++) {
            Rgb col = bg;
            for (size_t l = 0; l < n; l++) {
                int hit = 0;
                for (int sy = 0; sy < SS; sy++)
                    for (int sx = 0; sx < SS; sx++)
                        hit += inside(layers[l].kind, x + (sx + 0.5) / SS - offset,
                                      y + (sy + 0.5) / SS - offset);
                if (hit)
                    col = lerp(col, layers[l].colour, (double)hit / (SS * SS));
            }
            px[y * SIZE + x] = col;
        }
}

static void die(const char *what)
{
    fprintf(stderr, "gen-titlebar-glyphs: %s: %s\n", what, strerror(errno));
    exit(1);
}

static FILE *open_or_die(const char *path, const char *mode)
{
    FILE *f = fopen(path, mode);
    if (!f)
        die(path);
    return f;
}

static void close_or_die(FILE *f, const char *path)
{
    if (ferror(f) | fclose(f))
        die(path);
}

static int by_value(const void *a, const void *b)
{
    Rgb x = *(const Rgb *)a, y = *(const Rgb *)b;
    return (x > y) - (x < y);
}

static void write_xpm(const char *dir, const char *glyph, char state, Rgb bg,
                      const Layer *layers, size_t n)
{
    static const char keys[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    Rgb px[2 * SIZE * SIZE], colours[2 * SIZE * SIZE];
    const size_t total = 2 * SIZE * SIZE;

    frame(px, bg, layers, n, 0.0);
    frame(px + SIZE * SIZE, lerp(bg, 0, 0.28), layers, n, 1.0);

    memcpy(colours, px, sizeof px);
    qsort(colours, total, sizeof colours[0], by_value);
    size_t count = 1;
    for (size_t i = 1; i < total; i++)
        if (colours[i] != colours[count - 1])
            colours[count++] = colours[i];
    if (count > sizeof keys - 1) {
        fprintf(stderr, "gen-titlebar-glyphs: too many colours\n");
        exit(1);
    }

    char path[1024];
    snprintf(path, sizeof path, "%s/%s%c.xpm", dir, glyph, state);
    FILE *f = open_or_die(path, "w");
    fprintf(f, "/* XPM */\nstatic char * nema_%s%c[] = {\n\"%d %d %zu 1\",\n",
            glyph, state, SIZE, 2 * SIZE, count);
    for (size_t i = 0; i < count; i++)
        fprintf(f, "\"%c c #%06X\",\n", keys[i], colours[i]);
    for (int y = 0; y < 2 * SIZE; y++) {
        fputc('"', f);
        for (int x = 0; x < SIZE; x++) {
            const Rgb *hit = bsearch(&px[y * SIZE + x], colours, count, sizeof colours[0], by_value);
            fputc(keys[hit - colours], f);
        }
        fprintf(f, "\"%s\n", y < 2 * SIZE - 1 ? "," : "");
    }
    fputs("};\n", f);
    close_or_die(f, path);
}

typedef struct {
    const char *dir;
    Rgb active, inactive, hover, ink_a, ink_i, ink_hover, teal, menu_ink_a, menu_tile_i;
} Variant;

static const Variant variants[] = {
    { "Nema", 0x2C4A66, 0x1D2A39, 0x3D6584, 0xF4F7FA, 0x7F92A4, 0xFFFFFF, 0x58C2B2, 0x0F1B27, 0x46607A },
    { "NemaLight", 0xD5E2EE, 0xEEF2F6, 0xB9CEE2, 0x1B2A3A, 0x8A9BAB, 0x0F1B27, 0x1F8F80, 0xFFFFFF, 0xA9BCCD },
};

static void make_dir(const char *path)
{
    if (mkdir(path, 0755) != 0 && errno != EEXIST)
        die(path);
}

static void make_variant(const char *root, const Variant *v)
{
    static const char *const names[] = { "close", "maximize", "minimize", "restore" };
    char dir[768];
    snprintf(dir, sizeof dir, "%s/%s", root, v->dir);
    make_dir(dir);
    for (const char *s = "AIO"; *s; s++)
        for (int g = CLOSE; g <= RESTORE; g++) {
            Rgb bg = *s == 'A' ? v->active : v->inactive;
            Rgb ink = *s == 'A' ? v->ink_a : v->ink_i;
            if (*s == 'O') {
                bg = g == CLOSE ? 0xE5484D : v->hover;
                ink = g == CLOSE ? 0xFFFFFF : v->ink_hover;
            }
            const Layer layer = { (Kind)g, ink };
            write_xpm(dir, names[g], *s, bg, &layer, 1);
        }
    const Layer active[] = { { TILE, v->teal }, { MENU_N, v->menu_ink_a } };
    const Layer inactive[] = { { TILE, v->menu_tile_i }, { MENU_N, v->ink_i } };
    write_xpm(dir, "menuButton", 'A', v->active, active, 2);
    write_xpm(dir, "menuButton", 'I', v->inactive, inactive, 2);
}

/* the light theme file is the dark one with these colours replaced */
static const struct { const char *key, *value; } light[] = {
    { "ColorActiveBorder", "#D5E2EE" },
    { "ColorNormalBorder", "#EEF2F6" },
    { "ColorActiveTitleBar", "#D5E2EE" },
    { "ColorActiveTitleBarText", "#1B2A3A" },
    { "ColorNormalTitleBar", "#EEF2F6" },
    { "ColorNormalTitleBarText", "#6B7F92" },
    { "ColorNormalTitleButton", "#D5E2EE" },
    { "ColorNormalTitleButtonText", "#1B2A3A" },
    { "ColorNormalButton", "#DCE6F0" },
    { "ColorNormalButtonText", "#1B2A3A" },
    { "ColorActiveButton", "#BFD3E6" },
    { "ColorActiveButtonText", "#1B2A3A" },
    { "ColorToolButton", "#DCE6F0" },
    { "ColorToolButtonText", "#1B2A3A" },
    { "ColorQuickSwitch", "#F4F7FA" },
    { "ColorQuickSwitchText", "#1B2A3A" },
    { "ColorQuickSwitchActive", "#1F8F80" },
    { "ColorDefaultTaskBar", "#E6EDF4" },
    { "ColorNormalTaskBarApp", "#DCE6F0" },
    { "ColorNormalTaskBarAppText", "#1B2A3A" },
    { "ColorActiveTaskBarApp", "#BFD3E6" },
    { "ColorActiveTaskBarAppText", "#0F1B27" },
    { "ColorMinimizedTaskBarApp", "#EEF2F6" },
    { "ColorMinimizedTaskBarAppText", "#6B7F92" },
    { "ColorNormalWorkspaceButton", "#DCE6F0" },
    { "ColorNormalWorkspaceButtonText", "#3A4E62" },
    { "ColorActiveWorkspaceButton", "#1F8F80" },
    { "ColorActiveWorkspaceButtonText", "#FFFFFF" },
    { "ColorClock", "#E6EDF4" },
    { "ColorClockText", "#1B2A3A" },
    { "ColorNormalMenu", "#F4F7FA" },
    { "ColorNormalMenuItemText", "#1B2A3A" },
    { "ColorActiveMenuItem", "#1F8F80" },
    { "ColorActiveMenuItemText", "#FFFFFF" },
    { "ColorDisabledMenuItemText", "#8A9BAB" },
    { "ColorToolTip", "#1B2A3A" },
    { "ColorToolTipText", "#F4F7FA" },
    { "ColorDialog", "#E6EDF4" },
    { "ColorInputSelection", "#1F8F80" },
    { "ColorInputSelectionText", "#FFFFFF" },
    { "ColorListBoxSelection", "#1F8F80" },
    { "ColorListBoxSelectionText", "#FFFFFF" },
    { "ColorScrollBar", "#EEF2F6" },
    { "ColorScrollBarSlider", "#A9BCCD" },
    { "ColorScrollBarButton", "#DCE6F0" },
    { "ColorScrollBarButtonArrow", "#1B2A3A" },
    { "ColorScrollBarArrow", "#1B2A3A" },
    { "ColorScrollBarInactiveArrow", "#8A9BAB" },
};

static const char *light_value(const char *line)
{
    size_t len = 0;
    while (line[len] == '_' || (line[len] >= '0' && line[len] <= '9') ||
           (line[len] >= 'a' && line[len] <= 'z') || (line[len] >= 'A' && line[len] <= 'Z'))
        len++;
    if (line[len] != '=')
        return NULL;
    for (size_t i = 0; i < sizeof light / sizeof light[0]; i++)
        if (strlen(light[i].key) == len && memcmp(light[i].key, line, len) == 0)
            return light[i].value;
    return NULL;
}

static void copy_file(const char *from, const char *to)
{
    FILE *in = open_or_die(from, "rb"), *out = open_or_die(to, "wb");
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0)
        if (fwrite(buf, 1, n, out) != n)
            die(to);
    close_or_die(in, from);
    close_or_die(out, to);
}

static void write_light_theme(const char *root)
{
    char from[1024], to[1024], line[4096];

    snprintf(to, sizeof to, "%s/NemaLight/taskbar", root);
    make_dir(to);
    snprintf(from, sizeof from, "%s/Nema/taskbar/start.xpm", root);
    snprintf(to, sizeof to, "%s/NemaLight/taskbar/start.xpm", root);
    copy_file(from, to);

    snprintf(from, sizeof from, "%s/Nema/default.theme", root);
    snprintf(to, sizeof to, "%s/NemaLight/default.theme", root);
    FILE *in = open_or_die(from, "r"), *out = open_or_die(to, "w");
    while (fgets(line, sizeof line, in)) {
        const char *value = light_value(line);
        if (value)
            fprintf(out, "%.*s=\"%s\"\n", (int)strcspn(line, "="), line, value);
        else if (strncmp(line, "ThemeDescription", 16) == 0)
            fputs("ThemeDescription=\"Nema Desktop: light variant\"\n", out);
        else
            fputs(line, out);
    }
    close_or_die(in, from);
    close_or_die(out, to);
}

int main(int argc, char **argv)
{
    const char *root = argc > 1 ? argv[1] : "theme";
    for (size_t i = 0; i < sizeof variants / sizeof variants[0]; i++)
        make_variant(root, &variants[i]);
    write_light_theme(root);
    puts("title bar glyphs regenerated (dark + light)");
    return 0;
}
