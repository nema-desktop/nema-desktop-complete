#!/bin/bash
# Builds every component and installs it into the directory given as $1.
set -euo pipefail
root=$(mkdir -p "$1" && cd "$1" && pwd)
src=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
cp -r "$src/pkg" "$work/pkg"
cd "$work/pkg"
chmod +x nema-core/bin/* nema-start/bin/*
for d in nema-core nema-panel nema-session nema-settings nema-files nema-wallpaper; do
    make -C "$d" PREFIX=/usr SYSCONFDIR=/etc WERROR=
done
for d in nema-core nema-start nema-panel nema-session nema-settings nema-files nema-wallpaper; do
    extra=
    [ "$d" = nema-session ] && extra=INSTALL_XSESSION=0
    make -C "$d" PREFIX=/usr SYSCONFDIR=/etc $extra WERROR= DESTDIR="$root" install
done
install -Dm644 "$src/nema/LICENSE" "$root/usr/share/licenses/nema/LICENSE"
