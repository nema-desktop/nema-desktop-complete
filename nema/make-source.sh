#!/bin/bash
# Creates nema-<version>.tar.gz (the source of the package) from ../pkg, without build leftovers.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
ver=$(sed -n 's/^pkgver=//p' "$here/PKGBUILD")
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
dest=$tmp/nema-$ver
mkdir -p "$dest"
cp -r "$here/../pkg" "$dest/pkg"
cp "$here/LICENSE" "$dest/LICENSE"
rm -rf "$dest/pkg/nema-meta-package"
find "$dest" \( -name __pycache__ -o -name build -o -name '*.o' -o -name '*.pyc' \) -prune -exec rm -rf {} +
for b in nema-panel/nema-panel nema-files/nema-files nema-wallpaper/nema-wallpaper nema-session/nema-session; do rm -f "$dest/pkg/$b"; done
chmod +x "$dest"/pkg/nema-core/bin/* "$dest"/pkg/nema-start/bin/* 2>/dev/null || true
tar -C "$tmp" -czf "$here/nema-$ver.tar.gz" "nema-$ver"
sum=$(sha256sum "$here/nema-$ver.tar.gz" | cut -d' ' -f1)
sed -i "s/^sha256sums=.*/sha256sums=('$sum')/" "$here/PKGBUILD"
echo "created $here/nema-$ver.tar.gz"
