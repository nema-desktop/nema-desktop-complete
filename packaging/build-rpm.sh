#!/bin/bash
# Fedora package. Needs the build dependencies and rpm-build.   packaging/build-rpm.sh <out-dir>
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=$(mkdir -p "${1:-dist}" && cd "${1:-dist}" && pwd)
. "$here/../nema/PKGBUILD"
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
bash "$here/stage.sh" "$tmp/stage"

cat > "$tmp/nema.spec" <<SPEC
%global debug_package %{nil}
Name:       nema
Version:    $pkgver
Release:    $pkgrel%{?dist}
Summary:    Nema Desktop Environment
License:    GPL-3.0-or-later
URL:        https://github.com/nema-desktop
Requires:   icewm picom dunst lxpolkit gnome-keyring dbus-x11 librsvg2 gvfs udisks2 shared-mime-info
Requires:   python3 python3-gobject python3-cairo gtk3 setxkbmap xkeyboard-config xprop xrandr xrdb
Requires:   xset xsetroot xdotool pulseaudio-utils xsecurelock xss-lock scrot libnotify xdg-user-dirs xdg-utils wmctrl xterm polkit sudo xmessage ufw google-noto-color-emoji-fonts
Recommends: xcape pipewire-pulseaudio wireplumber volumeicon network-manager-applet nm-connection-editor
Recommends: bluez blueman xdg-desktop-portal-gtk dejavu-sans-fonts webp-pixbuf-loader geany imv zathura
Recommends: mpv cups system-config-printer power-profiles-daemon timeshift ffmpeg-free

%description
IceWM-based desktop with its own panel, start menu, files, settings and session tools.

%install
cp -a $tmp/stage/. %{buildroot}/
(cd %{buildroot} && find . -type f -o -type l) | sed 's/^\.//; s/.*/"&"/' > %{_builddir}/files.list

%post
nema-hide-wm-sessions --hide || :

# again whenever any package writes to the sessions folder (an IceWM update)
%transfiletriggerin -- /usr/share/xsessions
/usr/bin/nema-hide-wm-sessions --hide || :

%preun
[ \$1 -ne 0 ] || nema-hide-wm-sessions --restore || :

%files -f %{_builddir}/files.list
SPEC
# man pages would be compressed after the file list is written
rpmbuild --define "_topdir $tmp/rpm" --define "_builddir $tmp" --define '__os_install_post %{nil}' -bb "$tmp/nema.spec"
cp "$tmp"/rpm/RPMS/*/*.rpm "$out/"
