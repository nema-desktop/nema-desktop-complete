# Changelog

## 0.0.1beta1

- One version number for every component, taken from the package.
- The installed desktop no longer needs Python: the `nema-report --gui` window and the title bar image
  generator are written in C, and `nema-doctor` no longer asks for `python-gobject`.

## 1.7.0

- **The session launcher is now `nema-launch`** (was `nema-session`). The name `/usr/bin/nema-session` belongs to the
  separate Nema Session package (logout, power, lock); both could not be installed together because they shipped the
  same file. The login entry, `nema-reset`, `nema-doctor` and `nema-settings` use the new name.
- The launcher carried version 1.4.0 while the package was 1.6.0, so the upgrade step (`nema-fix`, `*.nema-new`) never
  ran. One version everywhere now, checked by `tests/test_release.py`.
- Removed the last Cinnamon reference: the first-login wallpaper falls back to `feh`, not to Cinnamon's GSettings.
- Tests of the snap geometry follow the current functions (`snap_rect`, `zone_for`).
- The desktop shows **This PC**, **Home** and **Recycle Bin** (was Home and Trash); Arabic names when the language is
  Arabic. `NEMA_DESKTOP_SHOW="pc home trash"` chooses which ones.
- Removed build leftovers (`__pycache__`, a stray screenshot).

## 1.6.0

- **Drag to snap** (`nema-edge-snap`, a session component): drag a window by its title bar to a screen edge, a
  translucent rectangle shows the target, release to place it. Left/right edge: half; top edge: maximize;
  a corner: quarter. It calls `nema-snap`, so the result equals the keyboard shortcuts. Several monitors: only the
  outer edges of the whole screen count. Resizing, text selection, file drags, panels and the desktop are ignored.
  Found and fixed while testing on a real IceWM 3.4.5: the window manager moves the window a moment after the
  pointer, so the first look at "did the window move?" said no; it now looks again for up to a second.
  `NEMA_DISABLE=edge-snap` switches it off.
- **Task manager** (`nema-taskmgr`, `Ctrl+Shift+Esc`, also in Nema Start): processes with CPU and memory, search,
  "End task" (SIGTERM) and "Force quit" (SIGKILL, asks first; also `Delete` / `Shift+Delete`), an option to show
  every user's processes, one window only. It refuses to end PID 1 and itself. Arabic translations.
- Tests: `tests/test_features.py` (19 tests). Whole suite: 122 tests.
- Tried on a virtual X server with a real IceWM and picom: drag to the left edge (preview and snap), to the top edge
  (maximize), to a corner (quarter); selecting text and resizing did not snap; the task manager listed processes,
  filtered by name, and ended a real process. Not tried: real hardware, several real monitors (only the zone
  calculation is tested for those), a touch screen.

## 1.5.1

Independent of every other desktop:
- **Nemo is gone**: removed from the dependencies, the autostart, the favourites, the doctor and the docs.
  `nema-files` is now a required package and the only file manager: the Files buttons
  (`nema-open files`) call it and nothing else; no fallback to Thunar, PCManFM or Dolphin. Same for
  `nema-admin files`. The terminal fallback `x-terminal-emulator` (which can be another desktop's) is gone.
- **Desktop icons come from Nema Files** (`nema-files --desktop`), started by the session component
  `nema-desktop-icons` (only in the Nema session). Note: the autostart file that Nema Files installs itself says
  `OnlyShowIn=X-Nema;ICEWM;`, which never matches `XDG_CURRENT_DESKTOP=Nema:IceWM`, so it would not start
  here; the Nema session now starts it. Nema Files allows one desktop instance, so a later fix there is harmless.
- `NEMA_FILE_MANAGER` is not a setting any more.

Open as Administrator, from Nema Files itself (tried in the real Nema Files 0.9.1, built from its sources, on a
virtual X server, with a recording stand-in for `pkexec`):
- Right-click a **folder**: *Open as Administrator*. Right-click the **empty space**: *Open This Folder as
  Administrator*. Right-click a **file**: *Edit as Administrator* (needs `NEMA_EDITOR` in `nema.conf`).
  These are three `.action` files in `/usr/share/nema-files/actions`; each runs `nema-admin`.
- Nema Files' own *File > Open as Administrator* works too.

Also: login badge icons (`data/icons`), 103 tests (`tests/test_independence.py` is new).


## 1.5.0

New:
- **Administrator access** (`nema-admin`): `files`, `terminal`, `edit`, `open`, `app`, `run`, `check`.
  Built on `pkexec` with a minimal environment (only `DISPLAY`, `XAUTHORITY`, language variables),
  a private D-Bus session, absolute program paths, resolved file arguments, and a log in
  `~/.cache/nema/admin.log`. It first makes sure a password window can appear (it starts the Nema
  agent if none runs) and otherwise stops with a clear message instead of hanging.
- **Nema Start**: right-click an application, "Run as administrator"; entries "Files (Administrator)"
  and "Terminal (Administrator)".
- **nema-files**: `nema-admin open PATH...` and `nema-admin files FOLDER` are the calls for its right-click
  entries. By default `nema-admin` uses only Nema's own programs (`nema-files`, `hel-terminal`, `xterm`);
  programs of other desktops only when named in `nema.conf`. No file-manager actions of another desktop are shipped.
- `Super+Shift+E` opens the file manager as administrator; entries in the classic menu; `NEMA_ADMIN`,
  `NEMA_EDITOR` in `nema.conf`; Arabic translations; a section in `nema-doctor`.
- `nema-open editor` (documented before, but missing).
- `tests/test_admin.py`: 45 tests.
- Packaging: `polkit` is now a dependency; version 1.5.0.
- Documentation: the light theme exists since 1.4.0 (README said otherwise); `nema-settings` is its own
  project (README, ROADMAP).

## 1.4.0

New (each part is its own small component and can be switched off in nema.conf):
- **Power menu** (`nema-power-dialog`, GTK): lock, log out, suspend, restart, shut down, with icons,
  keys L O S R P, Esc, and a confirmation for log out / restart / shut down. `nema-power menu`
  uses it (xmessage remains only as a fallback).
- **Idle lock and blank** (`nema-idle`): `~/.config/nema/idle.conf` with `lock_seconds` (default 600,
  0 = off) and `blank_seconds`; re-read live. Uses libXss, no extra daemon.
- **On-screen indicator** (`nema-osd`) for volume and brightness. `nema-volume` now supports
  PipeWire (`wpctl`), PulseAudio and ALSA, and a microphone mute key.
- **Brightness keys** (`nema-brightness`: brightnessctl or /sys/class/backlight, never below 1%).
- **Media keys** (`nema-media`: playerctl or plain MPRIS) and default shortcuts for all XF86 keys.
- **Battery notifications** (`nema-battery`): low (20%), critical (8%) and full; thresholds in
  `~/.config/nema/battery.conf`.
- **Window snapping** (`nema-snap`): Super+Left/Right halves, Super+Up maximize, Super+Down
  restore/minimize, Super+Alt+arrows and Super+Shift+arrows quarters, Super+Ctrl+Left/Right to
  another monitor, Super+C centre.
- **Light and dark look** (`nema-theme light|dark|toggle`, Super+Shift+T): IceWM theme `NemaLight`,
  GTK `prefer-dark` setting, the panel theme, and the dialogs. IceWM restarts, windows stay.
- **Arabic**: Nema's own dialogs and notifications are translated (`data/i18n/ar.tsv`, `nema-t`),
  right-to-left aware. Language: `LANG`, or `NEMA_LANG=ar` in `nema.conf`.
- **`nema-doctor --fix`** (`nema-fix`): restores missing config files, adds new default shortcuts to
  your keys file, replaces a stale private theme copy (kept as `.bak`), repairs a theme setting that
  points nowhere. It also runs quietly after an upgrade.
- `tools/gen-titlebar-glyphs.py` now generates both the dark and the light button images.

## 1.3.2

- **Window title bar buttons fixed.** IceWM reads each button image as two frames stacked
  vertically (normal on top, pressed below, so 28x56). The old images were single transparent
  frames: the lower half showed black and Maximize/Minimize ignored most clicks. New images carry both
  frames, fully opaque, with anti-aliased glyphs, red hover for Close and a teal "N" menu tile.
  Title bar height 26 -> 28. Verified on real IceWM 3.4.5: all three buttons work and render.
- Window borders 3 -> 5 px with 24 px corner handles, so windows can be resized with the mouse.
- `tools/gen-titlebar-glyphs.py` regenerates the images (keep SIZE = TitleBarHeight).

## 1.3.1

- **The login screen offers only Nema Desktop.** The icewm package ships its own session file
  (`icewm-session.desktop`), so LightDM, SDDM and GDM listed a plain IceWM session next to Nema.
  New `nema-hide-wm-sessions` marks the IceWM session files `Hidden=true` / `NoDisplay=true`
  (nothing is deleted, `--restore` undoes it exactly), and two pacman hooks run it after
  `icewm` or `nema-desktop` is installed or upgraded, and undo it when Nema is removed.
  Checked against the real liblightdm session list. `nema-doctor` warns when IceWM is still visible.
- `tests/test_sessions.py`: 9 tests for the above (`make test` now runs 26).

## 1.3.0

- **Component model.** The session no longer names any part of the desktop. Parts are
  standard XDG autostart files (with optional `X-Nema-Provides`, `-Priority`, `-Phase` and
  `-Restart` keys); installing a package that ships one is enough for it to start at the next
  login, and nothing in this package has to change. See `docs/COMPONENTS.md`.
- `nema-autostart` is now the component manager: capabilities (one provider each, highest
  priority), phases, a supervisor that restarts components that ask for it (with a back-off),
  `--list`, `--status`, and a status file shown by `nema-doctor`.
- The startup script is a few lines. The built-in parts (authentication agent, notifications,
  compositor, desktop icons, network applet, volume icon, default wallpaper) are components too.
- IceWM's taskbar is switched off when a component provides the taskbar (not by name).
- `NEMA_DISABLE` replaces the individual `NEMA_*` switches (the old ones still work).
- 17 unit tests for the component manager (`make test`).

## 1.2.0

- **Works with the other Nema projects automatically.** nema-panel is started as soon as it
  is installed (IceWM's taskbar is switched off through `prefoverride`; dunst and volumeicon
  are skipped because the panel replaces them). nema-wallpaper restores the wallpaper at
  login. Nema Start is now its own package (`nema-start`), no longer bundled here.
- New **`nema-autostart`**: XDG autostart support for the session, with Nema's own
  components excluded to avoid starting them twice.
- New **`nema-kbd`** and `Super+Space` / `Super+Shift+Space` to switch the keyboard layout.
  `Super+Space` no longer opens Nema Start (use `Alt+F1` or `Ctrl+Esc`).
- **Fixed the default keyboard layouts**: `us,ara`. The old `us,ar` made `setxkbmap` fail,
  so the Arabic layout was never enabled.
- New **`nema-open`**: Files and Terminal buttons prefer nema-files, then Nemo; the desktop
  menu got **Change Wallpaper...**.
- `nema-session --logout` (the panel's session button calls it).
- `nema-doctor` knows the new components; removed the stray screenshot files from the repository.

## 1.1.0

- **Nema Start**: Nema's own application menu (`nema-start`, Python + GTK 3).
  Instant search, favorites, recent apps, categories, calculator, command runner,
  power buttons, full keyboard use, Arabic labels and right-to-left layout.
- It opens from the new **Nema** button (the first button of the taskbar), `Alt+F1`,
  `Ctrl+Esc` and `Super+Space`. It stays in memory, hidden, so that it opens
  instantly; `NEMA_START_RESIDENT=0` makes it start on demand.
- IceWM's own Start button is off by default; the classic menu moves to `Ctrl+Alt+Esc`.
  The Show Desktop and window-list buttons are replaced by `Super+D` and the taskbar.
- `nema-doctor` checks Nema Start and its Python/GTK requirements.
- New dependencies: `python`, `python-gobject`, `gtk3`, `librsvg`.

## 1.0.0

First release.

- Own session launcher `nema-session`, with its own configuration in `~/.config/nema`
  (no `~/.icewm`), created at the first login for any account.
- Settings are never overwritten on upgrade; changed defaults are saved as `*.nema-new`.
- Nema IceWM theme: flat dark blue with a teal accent, own title bar button images,
  Nema wordmark on the Start button, and a default wallpaper.
- Styled notifications (dunst) and a conservative compositor setup (picom).
- Start menu reduced to Nema's own entries plus IceWM's Logout submenu.
- Keyboard shortcuts for applications, lock, power dialog, screenshots and volume.
- Tools: `nema-doctor`, `nema-reset`, `nema-power`, `nema-screenshot`, `nema-volume`.
- Polkit authentication agent started with the session.
- English/Arabic keyboard layouts with `Alt+Shift` by default (configurable).
- Startup log in `~/.cache/nema/`; components that are not installed are skipped and logged.
- Only IceWM 3.x preference and theme keys are used (the first prototype contained
  keys that IceWM 3.x ignores, and a taskbar colour with an invalid value).
- The Nema icon is installed to `/usr/share/pixmaps` and the icon theme.
