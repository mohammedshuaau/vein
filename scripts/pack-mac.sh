#!/bin/sh
# Makes build/Vein-VERSION-mac.zip for Macs without the tools. Needs what build-mac.sh needs. It is not signed with an Apple account.
set -eu
cd "$(dirname "$0")/.."
PATH="$HOME/.blood/bin:$PATH"
scripts/build-mac.sh
version=$(sed -n 's/^ *version: "\(.*\)"/\1/p' package.blood | head -1)
# Not build/Vein: for a Mac that is the same name as build/vein, the program.
room=build/pack/Vein
rm -rf build/pack; mkdir -p "$room/licences"
ditto Vein.app "$room/Vein.app"
cp scripts/mac-read-me.txt "$room/Read me first.txt"
cp LICENSE "$room/licences/Vein.txt"; cp src/dev/words-licence.txt "$room/licences/Word list.txt"
# The compiler lies beside its licences. `blood` itself can be a starter that leads to it.
blood=$(dirname "$(python3 -c 'import os, shutil; print(os.path.realpath(shutil.which("blood")))')")
version_of_blood=$(sed -n 's/^ *toolchain: "\(.*\)"/\1/p' package.blood | head -1)
for name in LICENSE THIRD-PARTY-NOTICES.md UNICODE-LICENSE.txt; do
    found=; for place in "$blood" "$blood/.." "$HOME/.blood/toolchains/v$version_of_blood"; do [ -z "$found" ] && [ -f "$place/$name" ] && found="$place/$name"; done
    [ -n "$found" ] || { echo "$name of Blood was not found"; exit 1; }
    cp "$found" "$room/licences/Blood $name"
done
codesign --verify --strict "$room/Vein.app"
rm -f "build/Vein-$version-mac.zip"
# ditto keeps the signature inside the app whole, which zip does not promise.
ditto -c -k --norsrc --keepParent "$room" "build/Vein-$version-mac.zip"
echo "Packed build/Vein-$version-mac.zip"
