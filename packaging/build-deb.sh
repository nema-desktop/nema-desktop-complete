#!/bin/bash
# Debian / Ubuntu package. Needs the build dependencies and dpkg-dev.   packaging/build-deb.sh <out-dir>
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=$(mkdir -p "${1:-dist}" && cd "${1:-dist}" && pwd)
. "$here/../nema/PKGBUILD"          # pkgver and pkgrel: one place for the version
. /etc/os-release
ver="$pkgver-$pkgrel~$ID$VERSION_ID"
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
chmod 755 "$tmp"
root=$tmp/root
bash "$here/stage.sh" "$root"

# library dependencies are read from the built programs, so the names match this release
mkdir -p "$tmp/debian"; printf 'Source: nema\n\nPackage: nema\nArchitecture: any\n' > "$tmp/debian/control"
mapfile -t elf < <(find "$root" -type f -exec sh -c 'head -c4 "$1" | grep -q ELF' _ {} \; -print)
libs=$(cd "$tmp" && dpkg-shlibdeps -O "${elf[@]}" | sed -n 's/^shlibs:Depends=//p')

deps="icewm, picom, dunst, lxpolkit, gnome-keyring, dbus-x11, librsvg2-common, gvfs, udisks2, shared-mime-info, \
python3, python3-gi, python3-gi-cairo, python3-cairo, gir1.2-gtk-3.0, x11-xkb-utils, xkb-data, x11-utils, \
x11-xserver-utils, xdotool, pulseaudio-utils, xsecurelock, xss-lock, scrot, libnotify-bin, xdg-user-dirs, xdg-utils, wmctrl, xterm, pkexec, sudo, ffmpeg, fonts-noto-color-emoji, ufw"
extra="xcape, pipewire-pulse, wireplumber, volumeicon-alsa, network-manager-gnome, bluez, blueman, \
xdg-desktop-portal-gtk, fonts-dejavu, webp-pixbuf-loader, geany, imv, zathura, mpv, cups, \
system-config-printer, power-profiles-daemon, timeshift"

mkdir -p "$root/DEBIAN"
cat > "$root/DEBIAN/control" <<CTL
Package: nema
Version: $ver
Architecture: $(dpkg --print-architecture)
Maintainer: Saeed Badreldin <helwanlinux@gmail.com>
Depends: $libs, $deps
Recommends: $extra
Section: x11
Priority: optional
Description: Nema Desktop Environment
 IceWM-based desktop with its own panel, start menu, files, settings and session tools.
CTL
# hide the plain IceWM login entry at install, and again whenever a package writes to the sessions folder
cat > "$root/DEBIAN/postinst" <<'SH'
#!/bin/sh
set -e
case "$1" in configure|triggered) nema-hide-wm-sessions --hide ;; esac
SH
cat > "$root/DEBIAN/prerm" <<'SH'
#!/bin/sh
set -e
[ "$1" != remove ] || nema-hide-wm-sessions --restore
SH
echo "interest-noawait /usr/share/xsessions" > "$root/DEBIAN/triggers"
chmod 755 "$root/DEBIAN/postinst" "$root/DEBIAN/prerm"
dpkg-deb --root-owner-group --build "$root" "$out/nema_${ver}_$(dpkg --print-architecture).deb"
