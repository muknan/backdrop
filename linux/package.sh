#!/bin/bash
# Packs what linux/build.sh made: linux/package.sh <built> <folder for the packages>. Needs nfpm (https://nfpm.goreleaser.com).
set -euo pipefail
built=$(cd "$1" && pwd); mkdir -p "$2"; to=$(cd "$2" && pwd); cd "$(dirname "$0")"
VERSION=$(sed -n 's/^#define VERSION "\(.*\)"/\1/p' ../src/version.h); cpu=$(uname -m); export VERSION BUILT=$built; case $cpu in x86_64) export ARCH=amd64 ;; aarch64) export ARCH=arm64 ;; esac
mkdir -p "$built/pack"; for f in nfpm.yaml; do sed -e "s|\${VERSION}|$VERSION|g" -e "s|\${ARCH}|$ARCH|g" -e "s|\${BUILT}|$built|g" $f >"$built/pack/$f"; done
for kind in deb rpm archlinux; do [ $kind = archlinux ] && [ "$cpu" != x86_64 ] && continue; nfpm package -f "$built/pack/nfpm.yaml" -p $kind -t "$to/"; done
name=Backdrop-$VERSION-linux-$cpu; d=$built/pack/$name; rm -rf "$d"; mkdir -p "$d"; cp -r "$built/backdrop" "$built/backdrop-window" "$built/ui" "$built/icons" "$built/tray.png" backdrop.desktop "$d/"; install -m 755 install.sh "$d/"; tar -C "$built/pack" --owner=0 --group=0 -czf "$to/$name.tar.gz" "$name"
cd "$to"; for f in *; do case $f in *.deb) n=Backdrop-$VERSION-linux-$ARCH.deb ;; *.rpm) n=Backdrop-$VERSION-linux-$cpu.rpm ;; *.pkg.tar.zst) n=Backdrop-$VERSION-arch-$cpu.pkg.tar.zst ;; *) continue ;; esac; [ "$f" = "$n" ] || mv "$f" "$n"; done; ls -la
