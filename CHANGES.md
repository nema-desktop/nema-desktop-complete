# Nema fixes (2026-12-21)

Folders: nema-core (the "nema" repo, package nema-desktop 1.7.0), nema-meta-package (package `nema`), nema-panel, nema-start,
nema-files, nema-wallpaper, nema-settings 0.3.1, nema-session.

1. nema-settings: build was broken (stale page-planned.c, duplicate symbols). Removed it and the old single-file prototype
   (nema.c, nema.core.c, make_nema.py, ui.html). `make check` now builds first. Added `--page ID`.
2. nema-session clash: the core launcher is now `nema-launch` (login entry, nema-reset, nema-doctor). /usr/bin/nema-session
   belongs only to the nema-session package. nema-session no longer adds its own login entry in the Helwan PKGBUILD
   (INSTALL_XSESSION=0).
3. Duplicate nema-settings.desktop removed from the core; old python bin/nema-settings removed.
4. Logout command unified: `nema-session -y logout` -> `nema-launch --logout` -> nema-power (Start menu, panel default).
5. Package names: meta package `nema` depends on all components; nema-panel PKGBUILD is `nema-panel` (was nema-panel-git).
6. Launcher version 1.4.0 -> 1.7.0, tests/test_release.py keeps versions consistent.
7. Removed Cinnamon fallback (nema-wallpaper-default uses feh), .nemo_action, stray files, pyc, prebuilt binary, patches.
8. Fixed stale snap tests; unused imports.

## Round 2 (2026-12-22)

9. Tray: right-click on an application indicator now shows its own menu (dbusmenu) drawn by the panel: submenus, check
   marks, disabled entries, and the click goes back to the application. nema-panel 1.0.3 (test: tests/dbusmenu-test.sh).
10. Desktop: This PC, Home, Recycle Bin (nema-desktop-icons).
11. Terminal: Nema Files "Open terminal here" uses NEMA_TERMINAL, then hel-terminal, then xterm, like nema-open (0.9.3).
12. nema-session builds from the local files (PKGBUILD) and no longer adds its own login entry.
13. PKGBUILDs of nema-wallpaper, nema-settings and nema-session no longer run tests during makepkg.

## Desktop completeness pass

- Start menu: "Run as administrator" ported from the old, never-installed copy; Nema Files is a default favorite.
- Idle lock waits for full-screen windows and ScreenSaver inhibitors (new HasInhibit method in nema-session).
- One locker (`nema-lock`); `nema-power suspend` locks first.
- Autostart entries limited so they do not run inside other desktops.
- New: clipboard history (Super+V), welcome window, keyring component, portal and default-application files.
- Dependencies: portals, keyring, user folders, default apps, sound, Bluetooth, printing, power profiles.
- CI workflow; panel e2e no longer needs /home/tester (needs NEMA_E2E=1).

Existing users keep their ~/.config/nema/icewm/keys: add `key "Super+v" nema-clipboard show` or run nema-reset.
- Desktop icons This PC, Home and Trash in nema-files, with Nema artwork; Trash shows empty/full, accepts drops, and can be emptied. They cannot be cut, renamed, trashed or deleted. NEMA_DESKTOP_SHOW="pc home trash" controls them.
- build-all.sh builds and installs every package on Arch / Helwan.
- nema-control: power profile, battery lock time, lid action, time zone, NTP and manual time, device tools.
- Power button opens the Nema menu; Super alone opens Nema Start; LightDM GTK greeter styling.

## One package for any Arch (2026-12-22)

- `nema/`: a single PKGBUILD `nema` 2.0.0 that builds everything from source and installs the whole desktop. It needs only the
  official Arch repositories. It provides, conflicts with and replaces the separate packages (nema-desktop, nema-panel,
  nema-start, nema-files, nema-wallpaper, nema-settings, nema-session, nema-panel-git).
  Use: `cd nema && ./make-source.sh && makepkg -si`. `./check-deps.sh` (on Arch) checks that every dependency exists.
- Helwan applications (hel-terminal, hel-compress, hpi) are optional; xterm is the fallback terminal; their menu entries hide
  themselves when the program is missing.
- New `nema-appmenu` replaces the AUR package xdgmenumaker (the "Applications" menu of the classic IceWM menu), tests included.
- nema-doctor: hel-* are optional, nema-appmenu is required.
- nema-panel: a test for legacy XEmbed tray applications (`tests/xembed-test.sh`): docking, icon size, left and right clicks, leaving, release when the panel quits. 8 checks pass.
- build-all.sh builds the single package (it still called the removed nema-meta-package).
- CI builds and installs the single package, starts the desktop on a virtual screen and uploads a screenshot.
