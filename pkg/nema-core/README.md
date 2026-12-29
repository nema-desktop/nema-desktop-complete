# Nema Desktop 0.0.1beta1

Nema Desktop is a lightweight X11 desktop for Helwan Linux. This repository is the
**session and the glue**: it starts the components, wires them together and ships the
theme. The components are separate projects that work with each other:

| Project | Role |
| --- | --- |
| **nema** (this one) | session launcher `nema-launch`, IceWM configuration and theme, helper tools |
| **nema-panel** | taskbar, tray, notifications, volume, keyboard layout, clock |
| **nema-start** | application menu |
| **nema-wallpaper** | wallpaper manager |
| **nema-files** | file manager and desktop icons (`nema-files --desktop`) |
| **nema-settings** | settings application (its own project, installed separately) |
| IceWM | window manager (the only thing under the hood) |

## How the pieces work together

The session knows **no component by name**. Every part of the desktop is a *component*: a
standard XDG autostart file shipped by that part's own package. At login `nema-autostart`
starts the installed components in order, keeps the ones that ask for it running, and
lets only one component provide each capability (so the Nema panel replaces the fallback
notification daemon and volume icon by itself, and IceWM's taskbar is switched off when a
component provides the taskbar).

**To add a part to the desktop** (file manager, settings manager, anything), its package
ships one component file in `/etc/xdg/autostart`. Nothing in this repository changes, and
nothing has to be rebuilt. See `docs/COMPONENTS.md` for the file format.

```
nema-autostart --list       what starts, and why something does not
nema-autostart --status     what is running (nema-doctor shows it too)
```

Components that exist today: nema-panel, nema-start, nema-wallpaper (and its first-login
default), the authentication agent, the compositor, the desktop icons (Nema Files), the network applet,
and the fallbacks dunst and volumeicon. The right-click **Change Desktop Wallpaper** comes from
the nema-wallpaper package. The Files buttons always open Nema Files; no other file manager is ever called.

To switch parts off: `NEMA_DISABLE="nema-panel notifications"` in `~/.config/nema/nema.conf`.

## Install

```bash
makepkg -si
```

Install the other projects in any order; the session picks up what is installed at the
next login. Run `nema-doctor` at any time to check everything.

## Keyboard shortcuts

| Keys | Action |
| --- | --- |
| `Alt+F1`, `Ctrl+Esc` | open Nema Start |
| `Alt+Shift` | switch keyboard layout (set up through XKB) |
| `Super+Space`, `Super+Shift+Space` | next / previous keyboard layout |
| `Ctrl+Alt+T`, `Super+E` | terminal, file manager |
| `Ctrl+Alt+L`, `Super+L` | lock the screen |
| `Ctrl+Alt+Delete` | power dialog |
| `Print`, `Shift+Print`, `Alt+Print` | screenshot: screen, area, window |
| Volume, mute, microphone, brightness keys | change it and show the on-screen indicator |
| Media keys | play/pause, next, previous, stop |
| `Super+Left/Right` | snap the window to the left / right half |
| `Super+Up`, `Super+Down` | maximize; restore (or minimize) |
| `Super+Alt+Left/Right`, `Super+Shift+Left/Right` | top / bottom quarters |
| `Super+Ctrl+Left/Right`, `Super+C` | move to another monitor; centre |
| `Super+Shift+T` | switch light / dark look |
| `Super+Shift+E` | file manager as administrator |
| `Ctrl+Shift+Esc` | task manager |
| `Super+D` | show the desktop |
| `Ctrl+Alt+Esc` | classic IceWM menu |

Shortcuts live in `~/.config/nema/icewm/keys`.

## Drag to snap

Drag a window by its title bar to the edge of the screen and a translucent rectangle shows where it will go;
let go of the button to place it. Left or right edge: that half. Top edge: maximize. A corner: that quarter.
It uses `nema-snap`, so the result is the same as with `Super` and the arrows, and it respects several monitors
(only the outer edges of the whole screen count). Resizing, selecting text, dragging files, panels and the
desktop are ignored. The preview needs the compositor (picom, started by Nema); without it the snap still
works. Switch off with `NEMA_DISABLE=edge-snap`.

## Administrator access

Nema asks polkit (`pkexec`) for administrator rights; the password window is the polkit one, and it
shows you the exact command before you agree. Where to find it:

- **Nema Start**: right-click an application, **Run as administrator**; also the entries
  *Files (Administrator)* and *Terminal (Administrator)* (type "admin" or "root" in the search).
- **Nema Files**: right-click a folder, **Open as Administrator**; right-click the empty space,
  **Open This Folder as Administrator**; right-click a file, **Edit as Administrator**. (These are
  three `.action` files in `/usr/share/nema-files/actions`; Nema Files also has its own
  *File > Open as Administrator*.)
- **Keyboard**: `Super+Shift+E` opens the file manager as administrator.
- **Terminal** (set `NEMA_EDITOR` in `nema.conf` first for `edit`/`open` on files): `nema-admin edit /etc/fstab`, `nema-admin open /etc`, `nema-admin app my-app.desktop`,
  `nema-admin run some-graphical-program`.

What it does for your safety: the program receives only `DISPLAY`, `XAUTHORITY` and the language
variables (never `PATH` or `LD_PRELOAD`); it gets its own D-Bus session; programs are resolved to
absolute paths first; file names cannot turn into options; every run is logged in
`~/.cache/nema/admin.log`. If no password window can appear, `nema-admin` says so at once instead of
waiting forever (it starts the Nema agent when none runs). `NEMA_ADMIN=0` in `nema.conf` switches it all
off; `nema-admin check` and `nema-doctor` show whether it can work.

## Keyboard layouts

The default is English and Arabic: `NEMA_KBD_LAYOUTS="us,ara"` in `nema.conf`. The XKB code of
Arabic is **`ara`**, not `ar` (`ar` makes `setxkbmap` fail; 1.0 and 1.1 had it wrong). The
panel shows the current layout, and you can click, scroll or right-click it. Set
`NEMA_KBD_LAYOUTS=""` to leave your keyboard settings alone.

## Configuration

| File in `~/.config/nema/` | Purpose |
| --- | --- |
| `nema.conf` | which components start, layouts, screenshot folder |
| `icewm/preferences`, `keys`, `menu`, `toolbar` | IceWM behaviour |
| `dunstrc`, `picom.conf` | notifications (without the panel), compositor |
| `autostart.d/` | your own executable scripts, run at every login |

Your files are never overwritten; after an upgrade, a changed default is saved next to
yours as `<name>.nema-new`. `nema-reset` backs up and restores the defaults. Logs are in
`~/.cache/nema/`.

## Tools

| Command | What it does |
| --- | --- |
| `nema-launch` | starts the session (`--prepare`, `--logout`) |
| `nema-doctor` | checks components, files and the last session log |
| `nema-reset` | backs up and restores the default settings |
| `nema-kbd` | `status`, `next`, `prev`, `set N`: keyboard layout |
| `nema-open` | opens the preferred `files`, `terminal` or `wallpaper` program |
| `nema-autostart` | starts the XDG autostart applications (`--list` shows the decisions) |
| `nema-power` | lock, logout, suspend, reboot, poweroff |
| `nema-hide-wm-sessions` | keeps the plain IceWM session off the login screen (run by a pacman hook; `--status`, `--restore`) |
| `nema-screenshot`, `nema-volume` | screenshots, volume keys (PipeWire, PulseAudio or ALSA) |
| `nema-power-dialog` | the power menu window (used by `nema-power menu`) |
| `nema-idle` | locks / blanks the screen when idle (`~/.config/nema/idle.conf`: `lock_seconds`, `blank_seconds`) |
| `nema-osd`, `nema-brightness`, `nema-media` | indicator, brightness keys, media keys |
| `nema-battery` | low / critical / full battery notifications (`battery.conf`: `low`, `critical`) |
| `nema-snap` | window snapping (halves, quarters, maximize, restore, other monitor) |
| `nema-theme` | `light`, `dark`, `toggle`, `status`: the look of IceWM, GTK apps, panel and dialogs |
| `nema-fix`, `nema-doctor --fix` | safe repair of the user setup |
| `nema-t` | prints a translated Nema string (Arabic: `NEMA_LANG=ar`) |
| `nema-taskmgr` | task manager: CPU and memory per process, search, end task / force quit |
| `nema-edge-snap` | drag a window to a screen edge to snap it (component, runs by itself) |
| `nema-admin` | `files`, `terminal`, `edit`, `open`, `app`, `run`, `check`: open things as administrator |

## What has been tested

All of this was run together, as a normal user, in a real IceWM 3.4.5 session on a virtual X
server, with the real nema-panel, nema-start and nema-wallpaper built from their sources, a
real PulseAudio server (two outputs, two microphones) and a real desktop-icons component
(at that time not yet Nema Files; the change to Nema Files was tested separately, see 1.5.1):

- A fresh login starts the panel by itself, hides IceWM's taskbar, skips dunst, and the
  panel owns the notification service; Nema Start is kept in memory and restarted by the
  session when it dies. A component added with nothing but a `.desktop` file starts by itself.
- **Sound** (panel popup): volume slider, output device list, microphone slider and mute,
  input device list. Every click was checked against PulseAudio itself (default output and
  input changed, and a playing stream moved with the output; 50% and 25% levels; mute and
  unmute of output and microphone).
- **Keyboard layout**: the indicator follows layout changes made by any program (which is
  what the XKB shortcut does), click, mouse wheel and the right-click list switch, and
  `Super+Space` switches through IceWM and `nema-kbd`.
- **Lock**: a real `i3lock` covers the screen. **Log out**: the real session ends.
  **Suspend, restart, shut down**: the exact `systemctl suspend|reboot|poweroff` call is
  made (recorded by stand-in commands, because the test machine cannot really power off);
  Cancel does nothing; when permission is denied, a dialog explains why.
- Right-click on the desktop shows **Change Desktop Wallpaper** and it opens nema-wallpaper.
- Shell scripts pass `shellcheck`; every IceWM key in the preferences and theme exists in IceWM 3.4.5.

**Not yet verified; please test on a real Helwan installation (a virtual machine is fine):**

- login through the display manager, and a second login after logging out;
- **administrator access with the real polkit password window** (tests use a recording stand-in
  for `pkexec`, so they prove what is asked of polkit, not the dialog), and the real Nema Files (its right-click entries were
  tried on a virtual X server only);
- the real effect of suspend (and waking up), restart and shut down;
- the `Alt+Shift` shortcut itself: the test X server could not be driven with synthetic
  Alt+Shift key presses, so only the layout changes it causes were tested;
- sound with PipeWire (`wpctl`-only systems): the device lists then come from `wpctl status`,
  which was not run; with `pipewire-pulse` (the normal setup) `pactl` is used, as tested;
- `nm-applet`, the Helwan applications and nema-files.

## Limitations

- X11 only. Window management is IceWM's.
- Nema Start in memory uses about 100 MB RSS (about 25 MB private, the rest shared GTK
  libraries); set `NEMA_START_RESIDENT=0` to start it on demand.
- Window management is IceWM's: no transparent drag-to-edge preview.
- Applications that need a terminal cannot be started by `nema-admin app`; use `nema-admin terminal`.

See `ROADMAP.md`.

## Tools written in C

`nema-t`, `nema-kbd`, `nema-welcome`, `nema-updates`, `nema-automount`, `nema-a11y`,
`nema-clipboard`, `nema-snap`, `nema-edge-snap`, `nema-display`, `nema-network`,
`nema-hotcorners`, `nema-appmenu`, `nema-osd`, `nema-idle` and `nema-auth` are built from `src/`.

Still in Python: `nema-admin`, `nema-autostart`, `nema-control`, `nema-fix`,
`nema-power-dialog`, `nema-software`, `nema-taskmgr`, `nema-users` and `data/lib`
(Nema Start, a separate component, is also still Python).

Build needs: gcc or clang, make, pkg-config, and the development files of GTK 3, libX11,
libXss, json-glib and polkit-agent.

    make            # build into build/bin
    make check      # unit tests under AddressSanitizer and UBSan
    make test       # check, then the tests of the scripts
    make analyze    # GCC static analyzer
