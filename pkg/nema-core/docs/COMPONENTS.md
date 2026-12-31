# Adding a part to the desktop

You never edit the session. A part of the desktop (file manager, taskbar, settings daemon,
screen saver, anything) is a **component**: one small standard XDG autostart file, shipped by
that part's own package.

```ini
# /etc/xdg/autostart/nema-files.desktop
[Desktop Entry]
Type=Application
Name=Nema Files (desktop)
Exec=nema-files --daemon
TryExec=nema-files
OnlyShowIn=Nema;
NoDisplay=true
X-Nema-Provides=filemanager
X-Nema-Priority=100
X-Nema-Restart=true
```

Install the package: the next login starts it. Remove it: it is gone. Nothing else changes.

## The keys

| Key | Meaning |
| --- | --- |
| `Exec`, `TryExec` | what to run, and what must be installed (a missing program is skipped, not an error) |
| `OnlyShowIn=Nema;` | only in the Nema session (recommended) |
| `Hidden=true`, `X-GNOME-Autostart-enabled=false` | switched off |
| `X-GNOME-Autostart-Delay=N` | wait N seconds first |
| `X-Nema-Provides=a;b` | what it does. **Only one component per capability runs**: the one with the highest priority. This is how the Nema panel replaces the fallback notification daemon and volume icon without any switch. Optional. |
| `X-Nema-Priority=50` | higher wins when two provide the same thing (default 50) |
| `X-Nema-Phase=2` | start order, lowest first (default 2; the panel uses 1, the authentication agent 0) |
| `X-Nema-Restart=true` | restart it if it exits (not more than 5 times a minute, then it is given up and reported) |

Capability names in use: `taskbar`, `tray`, `notifications`, `volume`, `network-applet`,
`desktop-icons`, `wallpaper-default`, `compositor`, `polkit`, `idle-lock`, `battery`. Use your own for new kinds of part;
use the same name as an existing part when yours should replace it.

Where components come from (a later file with the same name wins):
`/usr/share/nema/autostart` (Nema's own fallbacks), `/etc/xdg/autostart` (other packages),
`~/.config/autostart` (the user's own; `Hidden=true` switches a component off).

## Special case: the taskbar

If a component provides `taskbar`, the session switches IceWM's taskbar off by itself.

## For the user

```
nema-autostart --list      what starts, and why something does not
nema-autostart --status    what is running (also shown by nema-doctor)
```

To switch parts off: `NEMA_DISABLE="nema-panel notifications"` in `~/.config/nema/nema.conf`
(by name or by capability).
