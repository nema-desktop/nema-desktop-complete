#!/bin/bash
# make-repo.sh <packages-dir> <site-dir>: build signed apt, dnf and pacman repositories.
# Needs a GPG secret key in the keyring. Tools: dpkg-scanpackages, createrepo_c, rpmsign, repo-add.
set -euo pipefail
in=$(cd "$1" && pwd); mkdir -p "$2"; site=$(cd "$2" && pwd)
key=$(gpg --list-secret-keys --with-colons | awk -F: '$1=="fpr"{print $10; exit}')
[ -n "$key" ] || { echo "no signing key" >&2; exit 1; }
gpg --armor --export "$key" > "$site/nema.asc"
sign() { gpg --batch --yes --local-user "$key" "$@"; }

shopt -s nullglob
for distro in debian ubuntu; do
    debs=("$in"/*"$distro"*.deb); [ ${#debs[@]} -gt 0 ] || continue
    mkdir -p "$site/apt/$distro" && cp "${debs[@]}" "$site/apt/$distro/"
    (
        cd "$site/apt/$distro"
        dpkg-scanpackages --multiversion . /dev/null > Packages
        gzip -9kf Packages
        {
            echo "Origin: Nema"; echo "Label: Nema"; echo "Date: $(LC_ALL=C date -Ru)"; echo "SHA256:"
            for f in Packages Packages.gz; do
                echo " $(sha256sum "$f" | cut -d' ' -f1) $(stat -c%s "$f") $f"
            done
        } > Release
        sign --clearsign -o InRelease Release
        sign --armor --detach-sign -o Release.gpg Release
    )
done

rpms=("$in"/*.rpm)
if [ ${#rpms[@]} -gt 0 ]; then
    mkdir -p "$site/dnf" && cp "${rpms[@]}" "$site/dnf/"
    rpmsign --define "_gpg_name $key" --addsign "$site"/dnf/*.rpm
    createrepo_c "$site/dnf"
    sign --armor --detach-sign -o "$site/dnf/repodata/repomd.xml.asc" "$site/dnf/repodata/repomd.xml"
fi

pkgs=("$in"/*.pkg.tar.zst)
if [ ${#pkgs[@]} -gt 0 ]; then
    mkdir -p "$site/arch" && cp "${pkgs[@]}" "$site/arch/"
    cd "$site/arch"
    for p in *.pkg.tar.zst; do sign --detach-sign -o "$p.sig" "$p"; done
    repo-add --sign --key "$key" nema.db.tar.gz ./*.pkg.tar.zst
    # GitHub Pages does not follow links: publish real files
    for f in nema.db nema.db.sig nema.files nema.files.sig; do
        [ -L "$f" ] && cp --remove-destination "$(readlink -f "$f")" "$f"
    done
fi
