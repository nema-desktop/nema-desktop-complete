#!/usr/bin/env python3
"""Generates the title bar button images of the Nema IceWM theme (XPM, no dependencies).

Output: theme/Nema/{close,maximize,minimize,restore,menuButton}{A,I,O}.xpm
  A = active window, I = inactive window, O = pointer over the button.

Why the images are OPAQUE: IceWM only delivers a click to a title bar button where the image has
a pixel. The old images were transparent everywhere except the thin glyph strokes, so a click in
the middle of the (hollow) maximize square or beside the minimize line went to the title bar and
did nothing; only the close "X" happened to be hit. Every pixel of the button is now painted with
the title bar colour (or the hover colour), so the whole button is clickable.

IMAGE FORMAT: IceWM treats every title button image as two frames stacked vertically,
SIZE x (2*SIZE): the top half is the normal look and the bottom half is the look while the
button is pressed. A square image leaves the bottom frame empty, which shows up as a black
lower half. Here the pressed frame is a darker background with the glyph nudged 1 px down-right.

Glyphs are anti-aliased (4x4 supersampling, blended with the known background colour).
Keep SIZE equal to TitleBarHeight, and the *_BG colours equal to ColorActiveTitleBar and
ColorNormalTitleBar, in theme/Nema/default.theme.
"""
import math
import os

SIZE = 28                      # TitleBarHeight
SS = 4                         # supersampling per axis

ACTIVE_BG = (0x2C, 0x4A, 0x66)     # ColorActiveTitleBar
INACTIVE_BG = (0x1D, 0x2A, 0x39)   # ColorNormalTitleBar
HOVER_BG = (0x3D, 0x65, 0x84)
CLOSE_HOVER_BG = (0xE5, 0x48, 0x4D)
TEAL = (0x58, 0xC2, 0xB2)
INK_A = (0xF4, 0xF7, 0xFA)
INK_I = (0x7F, 0x92, 0xA4)
WHITE = (0xFF, 0xFF, 0xFF)

C = SIZE / 2.0                 # centre of the button
G = 5.0                        # half size of the glyph box (the glyph is 10 px wide)
W = 0.75                       # half stroke width (1.5 px strokes)


def seg_dist(px, py, ax, ay, bx, by):
    dx, dy = bx - ax, by - ay
    t = max(0.0, min(1.0, ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy)))
    return math.hypot(px - (ax + t * dx), py - (ay + t * dy))


def line(ax, ay, bx, by, w=W):
    return lambda x, y: seg_dist(x, y, ax, ay, bx, by) <= w


def rect_outline(x0, y0, x1, y1, w=W):
    s = [line(x0, y0, x1, y0, w), line(x1, y0, x1, y1, w), line(x1, y1, x0, y1, w), line(x0, y1, x0, y0, w)]
    return lambda x, y: any(f(x, y) for f in s)


def union(*shapes):
    return lambda x, y: any(f(x, y) for f in shapes)


def g_close():
    return union(line(C - G + 0.5, C - G + 0.5, C + G - 0.5, C + G - 0.5, 0.8),
                 line(C + G - 0.5, C - G + 0.5, C - G + 0.5, C + G - 0.5, 0.8))


def g_maximize():
    return rect_outline(C - G + 0.5, C - G + 0.5, C + G - 0.5, C + G - 0.5)


def g_minimize():
    return line(C - G + 0.25, C + 0.5, C + G - 0.25, C + 0.5, W)


def g_restore():
    back = union(line(C - G + 2.5, C - G + 0.5, C + G - 0.5, C - G + 0.5, W),
                 line(C + G - 0.5, C - G + 0.5, C + G - 0.5, C + G - 2.5, W))
    front = rect_outline(C - G + 0.5, C - G + 2.5, C + G - 2.5, C + G - 0.5)
    return union(back, front)


def rounded_tile(half, r):
    def f(x, y):
        dx, dy = abs(x - C), abs(y - C)
        if dx > half or dy > half:
            return False
        if dx > half - r and dy > half - r:
            return math.hypot(dx - (half - r), dy - (half - r)) <= r
        return True
    return f


def g_menu_n():
    n = 3.2
    return union(line(C - n, C + n, C - n, C - n, 0.9), line(C + n, C + n, C + n, C - n, 0.9),
                 line(C - n, C - n, C + n, C + n, 0.9))


def lerp(a, b, t):
    return tuple(round(a[i] + (b[i] - a[i]) * t) for i in range(3))


def hexc(c):
    return "#%02X%02X%02X" % c


def shifted(shape, dx, dy):
    return lambda x, y: shape(x - dx, y - dy)


def frame(bg, layers):
    rows = []
    for py in range(SIZE):
        row = []
        for px in range(SIZE):
            col = bg
            for shape, colour in layers:
                hit = sum(1 for sy in range(SS) for sx in range(SS)
                          if shape(px + (sx + 0.5) / SS, py + (sy + 0.5) / SS))
                if hit:
                    col = lerp(col, colour, hit / (SS * SS))
            row.append(col)
        rows.append(row)
    return rows


def render(bg, layers):
    """Normal frame on top, pressed frame below (see IMAGE FORMAT)."""
    pressed_bg = lerp(bg, (0, 0, 0), 0.28)
    pressed = [(shifted(s, 1, 1), c) for s, c in layers]
    return frame(bg, layers) + frame(pressed_bg, pressed)


def write_xpm(path, name, rows):
    colors = sorted({c for r in rows for c in r})
    keys = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
    sym = {c: keys[i] for i, c in enumerate(colors)}
    assert len(colors) <= len(keys)
    lines = ["/* XPM */", f"static char * {name}[] = {{", f'"{SIZE} {2 * SIZE} {len(colors)} 1",']
    lines += [f'"{sym[c]} c {hexc(c)}",' for c in colors]
    for i, r in enumerate(rows):
        lines.append('"' + "".join(sym[c] for c in r) + '"' + ("," if i < len(rows) - 1 else ""))
    lines.append("};")
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")


VARIANTS = {
    "dark": {"dir": "Nema", "active": ACTIVE_BG, "inactive": INACTIVE_BG, "hover": HOVER_BG,
             "ink_a": INK_A, "ink_i": INK_I, "ink_hover": WHITE, "teal": TEAL,
             "menu_ink_a": (0x0F, 0x1B, 0x27), "menu_tile_i": (0x46, 0x60, 0x7A)},
    "light": {"dir": "NemaLight", "active": (0xD5, 0xE2, 0xEE), "inactive": (0xEE, 0xF2, 0xF6),
              "hover": (0xB9, 0xCE, 0xE2), "ink_a": (0x1B, 0x2A, 0x3A), "ink_i": (0x8A, 0x9B, 0xAB),
              "ink_hover": (0x0F, 0x1B, 0x27), "teal": (0x1F, 0x8F, 0x80),
              "menu_ink_a": (0xFF, 0xFF, 0xFF), "menu_tile_i": (0xA9, 0xBC, 0xCD)},
}

# Light theme file = the dark one with these colour keys replaced (everything else is shared)
LIGHT_COLORS = {
    "ColorActiveBorder": "#D5E2EE", "ColorNormalBorder": "#EEF2F6",
    "ColorActiveTitleBar": "#D5E2EE", "ColorActiveTitleBarText": "#1B2A3A",
    "ColorNormalTitleBar": "#EEF2F6", "ColorNormalTitleBarText": "#6B7F92",
    "ColorNormalTitleButton": "#D5E2EE", "ColorNormalTitleButtonText": "#1B2A3A",
    "ColorNormalButton": "#DCE6F0", "ColorNormalButtonText": "#1B2A3A",
    "ColorActiveButton": "#BFD3E6", "ColorActiveButtonText": "#1B2A3A",
    "ColorToolButton": "#DCE6F0", "ColorToolButtonText": "#1B2A3A",
    "ColorQuickSwitch": "#F4F7FA", "ColorQuickSwitchText": "#1B2A3A", "ColorQuickSwitchActive": "#1F8F80",
    "ColorDefaultTaskBar": "#E6EDF4", "ColorNormalTaskBarApp": "#DCE6F0",
    "ColorNormalTaskBarAppText": "#1B2A3A", "ColorActiveTaskBarApp": "#BFD3E6",
    "ColorActiveTaskBarAppText": "#0F1B27", "ColorMinimizedTaskBarApp": "#EEF2F6",
    "ColorMinimizedTaskBarAppText": "#6B7F92", "ColorNormalWorkspaceButton": "#DCE6F0",
    "ColorNormalWorkspaceButtonText": "#3A4E62", "ColorActiveWorkspaceButton": "#1F8F80",
    "ColorActiveWorkspaceButtonText": "#FFFFFF", "ColorClock": "#E6EDF4", "ColorClockText": "#1B2A3A",
    "ColorNormalMenu": "#F4F7FA", "ColorNormalMenuItemText": "#1B2A3A", "ColorActiveMenuItem": "#1F8F80",
    "ColorActiveMenuItemText": "#FFFFFF", "ColorDisabledMenuItemText": "#8A9BAB",
    "ColorToolTip": "#1B2A3A", "ColorToolTipText": "#F4F7FA", "ColorDialog": "#E6EDF4",
    "ColorInputSelection": "#1F8F80", "ColorInputSelectionText": "#FFFFFF",
    "ColorListBoxSelection": "#1F8F80", "ColorListBoxSelectionText": "#FFFFFF",
    "ColorScrollBar": "#EEF2F6", "ColorScrollBarSlider": "#A9BCCD", "ColorScrollBarButton": "#DCE6F0",
    "ColorScrollBarButtonArrow": "#1B2A3A", "ColorScrollBarArrow": "#1B2A3A",
    "ColorScrollBarInactiveArrow": "#8A9BAB",
}


def write_light_theme(root):
    import re
    import shutil
    src = os.path.join(root, "Nema")
    dst = os.path.join(root, "NemaLight")
    os.makedirs(os.path.join(dst, "taskbar"), exist_ok=True)
    shutil.copy(os.path.join(src, "taskbar", "start.xpm"), os.path.join(dst, "taskbar", "start.xpm"))
    out = []
    for line in open(os.path.join(src, "default.theme"), encoding="utf-8"):
        m = re.match(r'(\w+)=', line)
        if m and m.group(1) in LIGHT_COLORS:
            line = '%s="%s"\n' % (m.group(1), LIGHT_COLORS[m.group(1)])
        elif line.startswith("ThemeDescription"):
            line = 'ThemeDescription="Nema Desktop: light variant"\n'
        out.append(line)
    with open(os.path.join(dst, "default.theme"), "w", encoding="utf-8") as f:
        f.writelines(out)


def make_variant(root, name):
    v = VARIANTS[name]
    out = os.path.join(root, v["dir"])
    os.makedirs(out, exist_ok=True)
    glyphs = {"close": g_close, "maximize": g_maximize, "minimize": g_minimize, "restore": g_restore}
    for state in "AIO":
        for gname, fn in glyphs.items():
            if state == "O":
                bg = CLOSE_HOVER_BG if gname == "close" else v["hover"]
                ink = WHITE if gname == "close" else v["ink_hover"]
            else:
                bg = v["active"] if state == "A" else v["inactive"]
                ink = v["ink_a"] if state == "A" else v["ink_i"]
            write_xpm(os.path.join(out, f"{gname}{state}.xpm"), f"nema_{gname}{state}", render(bg, [(fn(), ink)]))
    for state, (bg, tile, ink) in {"A": (v["active"], v["teal"], v["menu_ink_a"]),
                                   "I": (v["inactive"], v["menu_tile_i"], v["ink_i"])}.items():
        write_xpm(os.path.join(out, f"menuButton{state}.xpm"), f"nema_menuButton{state}",
                  render(bg, [(rounded_tile(8.5, 3.0), tile), (g_menu_n(), ink)]))


def main():
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "theme")
    for name in VARIANTS:
        make_variant(root, name)
    write_light_theme(root)
    print("title bar glyphs regenerated (dark + light)")


if __name__ == "__main__":
    main()
