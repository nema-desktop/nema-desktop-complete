#!/bin/bash
# Build a live Nema ISO from the Arch "releng" profile.  Needs: archiso, root, a built package.
#   sudo bash iso/build-iso.sh nema/nema-2.0.0-*.pkg.tar.zst
set -euo pipefail
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
pkg=$(readlink -f "${1:?give the built nema package}")
[ -d /usr/share/archiso/configs/releng ] || { echo "install archiso first"; exit 1; }
work=$(mktemp -d /var/tmp/nema-iso.XXXXXX)
out=$PWD/iso-out
cp -r /usr/share/archiso/configs/releng "$work/profile"
p=$work/profile
mkdir -p "$work/repo"
cp "$pkg" "$work/repo/"
repo-add "$work/repo/nemalocal.db.tar.gz" "$work"/repo/*.pkg.tar.*
printf '\n[nemalocal]\nSigLevel = Optional TrustAll\nServer = file://%s\n' "$work/repo" >>"$p/pacman.conf"
printf '%s\n' nema xorg-server lightdm lightdm-gtk-greeter networkmanager noto-fonts firefox >>"$p/packages.x86_64"
a=$p/airootfs/etc
mkdir -p "$a/lightdm/lightdm.conf.d" "$a/systemd/system/multi-user.target.wants" "$a/sysusers.d" "$a/tmpfiles.d"
printf '[Seat:*]\nautologin-user=live\nautologin-session=nema-desktop\nuser-session=nema-desktop\n' >"$a/lightdm/lightdm.conf.d/50-live.conf"
printf 'u live 1000 "Nema live" /home/live /bin/bash\ng autologin - -\nm live autologin\nm live wheel\n' >"$a/sysusers.d/nema-live.conf"
printf 'd /home/live 0700 live live -\n' >"$a/tmpfiles.d/nema-live.conf"
ln -s /usr/lib/systemd/system/lightdm.service "$a/systemd/system/display-manager.service"
ln -s /usr/lib/systemd/system/NetworkManager.service "$a/systemd/system/multi-user.target.wants/NetworkManager.service"
rm -f "$a/systemd/system/multi-user.target.wants/systemd-networkd.service"
mkarchiso -v -w "$work/build" -o "$out" "$p"
echo "ISO in $out (work files: $work)"
