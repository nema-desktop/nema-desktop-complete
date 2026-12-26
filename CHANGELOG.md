# Changelog

## Unreleased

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
