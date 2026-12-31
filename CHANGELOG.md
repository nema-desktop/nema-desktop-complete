# Changelog

## Unreleased

### Changed
- Delete moves files to the trash again; Shift+Delete removes them permanently after a confirmation.
- Nema Start is now written in C.

### Fixed
- A power button in a Nema Start that was not kept in memory closed it before running the command.

### Changed
- xss-lock locks the screen before sleep and on "loginctl lock-session".
- The screen is locked with xsecurelock (password box) instead of i3lock, which stays as a fallback.

### Fixed
- The display is turned on after the computer wakes from sleep, and the X timers are no longer rewritten while the display is off.
- After the screen was blanked for being idle, any key or mouse movement now turns it on again, and idle locking is armed again reliably.

### Changed
- The component manager, the task manager, the software centre and nema-admin are now written in C: nema-core no longer contains any Python program.

### Changed
- The application menu, the volume/brightness indicator, the idle lock, the password agent, the power dialog, the users and power/time windows and nema-fix are now written in C. The Python originals of all tools ported so far were removed.

### Added
- Window thumbnails when the pointer rests on a task button.
- Screen recording (Super+Alt+R), emoji picker (Super+period), hot corners.
- Firewall (ufw) and system snapshots (Timeshift) pages in Settings.
- Tests for copying, moving and deleting in Nema Files.

### Changed
- Delete now removes files permanently after a confirmation; Ctrl+Delete moves them to the trash.
- Every component reports the package version.

### Fixed
- Stale panel end-to-end test; middle click on the speaker icon mutes the microphone; CI runs more of the tests.

## Earlier changes

### Added
- Signed update repositories for apt, dnf and pacman (see REPOSITORY.md).
- Debian, Ubuntu and Fedora support in the software manager, updates and user accounts.
- "Report a problem" button in Settings, also in the menus (`nema-report`): saves a report and opens the issues page.
- Start-up test with a screenshot for the Debian, Ubuntu and Fedora packages.

### Fixed
- A wallpaper chosen in Settings came back to the old one after a restart.
- The screen turned black while a video was playing.
- "Change time" failed with "Failed to parse time specification".
- Arabic translation of the session missing from the Fedora package.

### Changed
- Music in a browser no longer keeps the screen from locking.
- Fedora installs and removes programs in the software window, not in a terminal.
- An idle screen now turns off after 15 minutes (locks after 10, as before).
