#!/bin/bash
# Run on a plain Arch system: every dependency of the package must exist in the enabled repositories.
here=$(cd "$(dirname "$0")" && pwd)
# shellcheck disable=SC1091
source "$here/PKGBUILD"
bad=0
for p in "${depends[@]}" "${makedepends[@]}"; do
    if pacman -Si "$p" >/dev/null 2>&1; then echo "OK       $p"; else echo "MISSING  $p"; bad=1; fi
done
exit $bad
