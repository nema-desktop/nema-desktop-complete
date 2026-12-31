#!/bin/bash
# Build and install Nema (the single package in nema/) on Arch / Helwan.
# Run as a normal user with sudo. Everything is logged to nema-build.log.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
[ "$(id -u)" != 0 ] || { echo "run as a normal user, not root (makepkg refuses root)"; exit 1; }
exec > >(tee "$here/nema-build.log") 2>&1
cd "$here/nema"
bash check-deps.sh
bash make-source.sh
BUILDDIR=$(mktemp -d) makepkg -sif
echo "=== done. Log out, choose Nema Desktop, then run nema-doctor."
