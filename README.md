# Nema Desktop

**Nema Desktop 2.0.0-11** is an independent, lightweight desktop environment for X11, built around IceWM and designed to provide a coherent desktop experience through Nema's own integrated components.

Nema is developed as part of the Helwan Linux project, but it is packaged as a single installable Arch Linux package named **`nema`**. The package builds and installs the desktop components from source; users do not need to install each Nema component separately.

- **Version:** 2.0.0-11
- **Platform:** Arch Linux and Arch-based distributions
- **Architecture:** x86_64
- **Window manager:** IceWM
- **Display system:** X11
- **License:** GPL-3.0-or-later
- **Project:** [Nema Desktop](https://github.com/nema-desktop)
- **Maintainer:** Saeed Badreldin

## Project goals

Nema aims to provide a practical, consistent desktop environment rather than just a visual theme. It combines a window manager, session integration, desktop panel, application menu, file manager, settings tools, wallpaper manager, and supporting utilities under one project and one package.

The project emphasizes:

- A lightweight desktop built on IceWM and X11.
- Nema-developed desktop components working together as one environment.
- A single `nema` package for straightforward installation on Arch-based systems.
- English and Arabic support in the components that provide translations.
- User configuration that is preserved across updates, with safe reset and diagnostic tools.
- Optional integration with Helwan Linux applications without making those applications mandatory.

## Components

The `nema` package builds and installs these seven source components:

| Component | Purpose |
| --- | --- |
| **Nema Core (`nema-desktop`)** | Session startup and integration, IceWM configuration and theme, desktop helpers, autostart management, power and system utilities. |
| **Nema Panel** | Panel with task management, system tray, application indicators, notifications, sound controls, keyboard layout indicator and clock. |
| **Nema Start** | Application menu with search, favorites, recent applications, launch actions and power options. |
| **Nema Files** | File manager and desktop icons, with file operations, archive integration and administrator actions. |
| **Nema Settings** | Central settings application and command-line settings tools for desktop, appearance, keyboard and system options. |
| **Nema Session** | Session management, application handling, idle and power actions, locking and supported session backends. |
| **Nema Wallpaper** | Wallpaper manager with image modes, slideshow options and multi-monitor support. |

The components are maintained as separate source directories under `pkg/`, but the top-level Arch packaging builds them together into one package.

## Highlights

### Desktop and session

- IceWM-based desktop session with Nema configuration and theme.
- Component-based autostart integration.
- Session diagnostics and repair utilities.
- Window snapping, keyboard shortcuts and desktop controls.
- Light and dark appearance controls.
- Screen locking, logout, suspend, restart and shutdown actions.

### Panel and application menu

- Task buttons and system tray integration.
- Support for application indicators and legacy XEmbed tray applications.
- Application indicator context menus, including submenus and checkable items.
- Sound and keyboard-layout controls.
- Nema Start menu with application search, favorites and recent applications.
- Power options and application launch actions.

### Files and desktop

- Nema Files is the integrated file manager and desktop-icon provider.
- Desktop shortcuts for This PC, Home and Trash.
- File operations and context-menu actions.
- Archive actions for integration with Helwan Compress when installed.
- Open terminal here, using the configured Nema terminal preference and available fallbacks.
- Administrator actions mediated through PolicyKit.

### Settings and system tools

- Desktop, appearance, keyboard and system settings.
- Software update and package-management entry points.
- User and power-related controls.
- Display layout saving and restoration for connected monitors.
- `nema-doctor` for diagnostics and `nema-reset` for restoring default configuration.

### Wallpaper and multi-monitor support

- Multiple wallpaper folders and common image formats supported by installed image loaders.
- Fill, fit, stretch, center, tile and span modes.
- Per-monitor wallpaper settings.
- Optional automatic wallpaper changes.
- Saved display layouts are validated against the currently connected screens before they are restored.

## Installation

### Build and install on Arch Linux or Helwan Linux

Install the standard Arch build tools if they are not already available, then run the supplied build script from the project root:

```bash
./build-all.sh
```

The script checks package dependencies, creates the source archive, builds the `nema` package and installs it. Run it as a normal user; it invokes `sudo` through `makepkg` when installation requires administrator privileges.

Alternatively, build and install manually:

```bash
cd nema
./check-deps.sh
./make-source.sh
makepkg -si
```

`makepkg` installs the dependencies declared by the package when needed. Review the package build prompts before confirming installation.

After installation, log out and select **Nema Desktop** from the display manager's session list. Once logged in, run:

```bash
nema-doctor
```

This checks the Nema installation and session components.

## Optional Helwan integrations

The following Helwan applications are optional and are not required to build or run the core desktop:

- `hel-terminal` — preferred terminal when installed; otherwise Nema uses its configured fallback.
- `hel-compress` — archive actions in Nema Files and related menus.
- `hpi` — Helwan package installer menu integration.

Other optional packages can add capabilities such as Android MTP access, SMB shares, brightness controls and additional session backends. The package metadata lists the optional dependencies.

## Useful commands

| Command | Purpose |
| --- | --- |
| `nema-doctor` | Check the desktop installation and report problems. |
| `nema-reset` | Back up and restore Nema's default user configuration. |
| `nema-autostart --list` | Show which autostart components are selected and why. |
| `nema-autostart --status` | Show component runtime status. |
| `nema-theme` | Inspect or change the desktop theme. |
| `nema-kbd` | Inspect and change the keyboard layout. |
| `nema-power` | Run supported lock, logout and power actions. |
| `nema-wallpaper` | Open and control the wallpaper manager. |

User configuration is stored under `~/.config/nema/`. Nema keeps user-edited configuration during updates and can place changed defaults alongside existing files rather than silently replacing user settings. Logs and runtime state are stored under the user's cache and state directories.

## Building and testing

The repository includes component-level tests, integration tests and GitHub Actions workflows. The Arch CI workflow builds the single package, installs it in an Arch container, starts a desktop smoke test on a virtual X server, and runs selected unit and tray integration tests.

To run selected tests locally, use the commands documented by each component. For example:

```bash
make -C pkg/nema-session check
make -C pkg/nema-wallpaper test-unit
(cd pkg/nema-core && python -m unittest discover -s tests)
(cd pkg/nema-start && python -m unittest discover -s tests)
```

Some integration tests require additional X11, D-Bus or virtual-display utilities. Consult the relevant component README before running them.

The repository also contains Debian/Ubuntu and Fedora packaging scripts. The primary supported installation path documented here is the single Arch package.

## Version 2.0.0-11

This revision includes the Nema 2.0.0 single-package distribution and the accumulated desktop integration work. The specific change in `2.0.0-11` tightens display-layout restoration: a saved layout is rejected unless it describes exactly the screens currently connected. This follows the previous display-safety fixes for invalid saved data and negative monitor positions.

See [CHANGES.md](CHANGES.md) for the revision history.

## AI-assisted development and code review

AI tools were used as **development assistants** to help identify, investigate and correct software errors during the development of Nema.

The project maintainer, **Saeed Badreldin**, reviewed the source code and the resulting changes. AI assistance does not replace the maintainer's review, engineering decisions or responsibility for the project. The final code review and acceptance of changes remain with the maintainer.

This disclosure describes the use of AI as a support tool; it does not imply that the project was generated or independently maintained by an AI system.

## Contributing and reporting issues

Bug reports, reproducible test cases and focused contributions are welcome through the project's GitHub organization:

[https://github.com/nema-desktop](https://github.com/nema-desktop)

When reporting a problem, include the Nema version, distribution, session type, relevant logs and clear steps to reproduce it. Do not include passwords, private keys or other sensitive information in reports.

## License

Nema Desktop is distributed under the **GNU General Public License, version 3 or (at your option) any later version**. See the `nema/LICENSE` file included with this source package.
