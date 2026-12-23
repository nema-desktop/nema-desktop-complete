# Nema Desktop

**Nema Desktop 0.0.1beta1** is an IceWM-based desktop environment for **X11**. It brings together a set of Nema-developed desktop components to provide an integrated session, panel, application menu, file manager, settings center, and wallpaper manager.

Nema is developed within the Helwan Linux project and is designed to be usable on Arch Linux and compatible distributions. Its primary distribution format is a single Arch package named **`nema`**: users install the desktop as one package rather than installing each Nema component individually.

<p align="center">
  <strong>One desktop. Integrated components. Your control.</strong>
</p>

## Project at a glance

| | |
| --- | --- |
| **Release** | `0.0.1beta1-1` (beta) |
| **Platform** | Arch Linux and Arch-based distributions |
| **Architecture** | `x86_64` |
| **Window manager** | IceWM |
| **Display server** | X11 |
| **License** | GPL-3.0-or-later |
| **Source** | [github.com/nema-desktop](https://github.com/nema-desktop) |
| **Maintainer** | Saeed Badreldin |

## Design goals

Nema is intended to be more than a customized window-manager theme. Its components are developed to work together as a coherent desktop while remaining separate projects in the source tree.

The project focuses on:

- An approachable, lightweight desktop based on IceWM and X11.
- Nema-developed tools for the core desktop experience.
- A unified package for straightforward installation on Arch-based systems.
- English and Arabic localization in components where translations are provided.
- Respect for user configuration across upgrades, with diagnostic and reset tools.
- Optional integration with Helwan Linux applications without requiring those applications as part of the Nema project itself.

Nema currently uses IceWM as its window manager. It does not provide an independent window manager or a Wayland session.

## Components

The source repository contains seven components. The top-level Arch packaging builds and installs them together as the `nema` package.

| Component | Responsibility |
| --- | --- |
| **Nema Core** (`nema-desktop`) | Desktop integration, IceWM configuration and theme, component autostart, desktop helpers, and system utilities. |
| **Nema Panel** (`nema-panel`) | Panel, task management, tray integration, application indicators, notifications, sound and keyboard-layout controls, and clock. |
| **Nema Start** (`nema-start`) | Application menu with search, favorites, recent applications, launch actions, and power options. |
| **Nema Files** (`nema-files`) | File manager and desktop icons, file operations, archive integration, and administrator actions. |
| **Nema Settings** (`nema-settings`) | Graphical settings application and command-line tools for desktop and system configuration. |
| **Nema Session** (`nema-session`) | Session lifecycle, application handling, locking, idle and power actions, and supported session backends. |
| **Nema Wallpaper** (`nema-wallpaper`) | Wallpaper selection and management, image placement modes, slideshows, and multi-monitor support. |

## Features

### Desktop and session

- IceWM session configured and integrated by Nema.
- Component-based autostart and runtime status tools.
- Desktop controls, keyboard shortcuts, and window snapping.
- Light and dark appearance options.
- Screen locking, logout, suspend, restart, and shutdown actions, subject to the capabilities and permissions of the host system.
- Session and configuration diagnostics.

### Panel and application menu

- Task buttons and workspace integration.
- System tray support, including StatusNotifier and legacy XEmbed applications.
- Application-indicator menus with nested and checkable items.
- Sound and keyboard-layout controls.
- Application search, favorites, and recently used applications in Nema Start.
- Application launch and session power actions.

### Files and desktop

- Nema Files as the integrated file manager and desktop-icon provider.
- Desktop entries for common locations such as This PC, Home, and Trash.
- File operations, context-menu actions, and undo/redo support where implemented.
- Archive actions that integrate with Helwan Compress when it is installed.
- Open-terminal-here using the configured terminal preference and available fallbacks.
- Administrator actions mediated through PolicyKit.
- GVFS-based access to supported removable, network, and mobile-device locations when the relevant system services and GVFS backends are installed.

### Settings and system tools

- Settings for desktop behavior, appearance, displays, keyboard, sound, power, and other system options.
- Software and package-management entry points.
- Display-layout saving and restoration, with validation against connected displays.
- `nema-doctor` for diagnostics and `nema-reset` for restoring default configuration.

### Wallpaper and multiple displays

- Common image formats supported by the installed image loaders.
- Fill, fit, stretch, center, tile, and span placement modes.
- Per-monitor wallpaper settings.
- Optional automatic wallpaper changes and slideshow controls.
- Saved display layouts are checked against the currently connected displays before restoration.

Feature availability can depend on the host distribution, installed services, hardware, permissions, and optional packages.

## Installation

### Arch Linux and Helwan Linux

The primary supported packaging path is the single Arch Linux package in the `nema/` directory.

From the repository root, run the build-and-install script as a **normal user**:

```bash
./build-all.sh
```

The script checks the package dependencies, creates the source archive, builds the package, and installs it. It must not be run as root; package installation uses `sudo` when required.

To build manually:

```bash
cd nema
bash check-deps.sh
bash make-source.sh
makepkg -si
```

Review the dependency and installation prompts before confirming. After installation, log out and select **Nema Desktop** in your display manager. Once the session starts, run:

```bash
nema-doctor
```

This checks the installed Nema components and reports detected problems.

### Other distributions

The repository includes Debian/Ubuntu and Fedora packaging scripts under `packaging/`. These scripts are provided as packaging work in progress; the Arch package is the primary installation and CI-tested distribution path. Consult the scripts and their build requirements before attempting to create packages for another distribution.

## Optional integrations

The following Helwan applications are optional integrations, not prerequisites for the Nema source components:

- **Helwan Terminal** (`hel-terminal`) — preferred terminal when installed; otherwise Nema uses its configured fallback.
- **Helwan Compress** (`hel-compress`) — archive actions in Nema Files and related menus.
- **Helwan Package Installer** (`hpi`) — package-installer menu integration.

Additional optional packages can enable capabilities such as Android MTP access, SMB shares, brightness controls, and alternative session backends. The `optdepends` array in `nema/PKGBUILD` is the authoritative list for the Arch package.

**Packaging note:** the current Arch package also declares several third-party desktop applications and services as mandatory dependencies. Review `nema/PKGBUILD` for the exact dependency list before installation; not every dependency is a Nema-developed component.

## Useful commands

| Command | Purpose |
| --- | --- |
| `nema-doctor` | Check the Nema installation and report detected problems. |
| `nema-reset` | Back up and restore Nema's default user configuration. |
| `nema-autostart --list` | List autostart components and explain selection. |
| `nema-autostart --status` | Show component runtime status. |
| `nema-theme` | Inspect or change the desktop theme. |
| `nema-kbd` | Inspect and change the keyboard layout. |
| `nema-power` | Run supported lock, logout, and power actions. |
| `nema-wallpaper` | Open and control the wallpaper manager. |

User configuration is stored under `~/.config/nema/`. Nema is designed to preserve user-edited configuration during upgrades rather than silently overwrite it. Logs and runtime state are stored in the user's standard cache and state directories.

## Build and tests

The repository includes component-level tests and a GitHub Actions workflow. The current Arch CI workflow:

1. Installs the package's declared dependencies in an Arch Linux container.
2. Builds the single `nema` package as an unprivileged user.
3. Installs the resulting package.
4. Runs selected tests for Nema Session, Wallpaper, Core, Start, and Panel, including selected tray integration tests.
5. Runs a desktop smoke test on a virtual X server and uploads its logs and screenshots as an artifact.

The workflow does **not** provide complete automated coverage of every feature or every component. In particular, the presence of a component in the package should not be interpreted as proof that all of its interactive behavior is covered by CI.

Selected tests can be run locally from the repository root:

```bash
make -C pkg/nema-session check
make -C pkg/nema-wallpaper test-unit
(cd pkg/nema-core && python -m unittest discover -s tests)
(cd pkg/nema-start && python -m unittest discover -s tests)
```

Panel integration tests require an X11 display and D-Bus session, along with the relevant X11 test utilities. See each component's README and test scripts for its specific requirements.

## Release information

The repository's Arch package currently declares:

- `pkgver`: `0.0.1beta1`
- `pkgrel`: `1`

Together these form the package version **`0.0.1beta1-1`**. This is a beta release. Component source versions are numbered separately.

`pacman` treats `0.0.1beta1-1` as older than the earlier `2.0.0` builds. If you installed one of those, install this package with `pacman -U` and confirm the downgrade.

This repository revision includes the single-package distribution and accumulated desktop integration work. The display-layout restoration logic validates saved layouts against the connected displays before applying them.

For the authoritative release history, consult the repository's Git history and release information. (A separate `CHANGES.md` file is not included in this source archive.)

## AI-Assisted Development Disclosure

AI tools were used throughout Nema's development, including generating code, implementing certain features, debugging, code analysis, and reviewing potential solutions.

The project maintainer, Saeed Badreldin, is responsible for the project's architecture, engineering decisions, code review, testing, and release management.

AI-generated contributions are reviewed and integrated as part of the development process. AI tools do not independently own, maintain, or make release decisions for the project.

## Contributing and bug reports

Bug reports, reproducible test cases, and focused contributions are welcome through the [Nema Desktop GitHub organization](https://github.com/nema-desktop).

When reporting a problem, include:

- Nema package version.
- Distribution and version.
- Session and display-server information.
- Relevant logs and clear reproduction steps.

Do not include passwords, private keys, personal data, or other sensitive information in public reports.

## License

Nema Desktop is distributed under the **GNU General Public License, version 3 or (at your option) any later version**. See the `nema/LICENSE` file included in this repository.
