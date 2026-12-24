#!/bin/sh
# Collects the committed source and a matching PKGBUILD in packaging/out, ready for makepkg.
set -eu
cd "$(dirname "$0")/.."
version=$(sed -n "s/.*version: '\([0-9.]*\)'.*/\1/p" meson.build | head -1)
name=eightbus-$version
rm -rf packaging/out
mkdir -p packaging/out
git archive --prefix="$name/" -o "packaging/out/$name.tar.gz" HEAD
sum=$(sha256sum "packaging/out/$name.tar.gz" | cut -d' ' -f1)
sed "s/@version@/$version/; s/@sha256@/$sum/" packaging/PKGBUILD.in > packaging/out/PKGBUILD
cp packaging/eightbus.install packaging/out/
echo "Now run: cd packaging/out && makepkg -si"
