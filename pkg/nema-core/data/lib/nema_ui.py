"""Shared look for Nema's small GTK windows (power dialog, OSD): palette and light/dark mode."""
import os

DARK = {"bg": "#233448", "panel": "#2c4a66", "fg": "#F4F7FA", "muted": "#8FA3B5",
        "accent": "#58C2B2", "hover": "#3d6584", "danger": "#E5484D", "border": "#3d5a78"}
LIGHT = {"bg": "#F4F7FA", "panel": "#FFFFFF", "fg": "#1B2A3A", "muted": "#5C7186",
         "accent": "#1F8F80", "hover": "#E1EAF2", "danger": "#C62F36", "border": "#C9D6E2"}


def conf_dir():
    return os.environ.get("NEMA_CONF") or os.path.join(
        os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config"), "nema")


def mode():
    try:
        with open(os.path.join(conf_dir(), "theme-mode"), encoding="utf-8") as f:
            return "light" if f.read().strip() == "light" else "dark"
    except OSError:
        return "dark"


def palette():
    return dict(LIGHT if mode() == "light" else DARK)


def hex_rgb(h):
    h = h.lstrip("#")
    return tuple(int(h[i:i + 2], 16) / 255.0 for i in (0, 2, 4))
