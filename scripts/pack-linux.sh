#!/bin/sh
# Makes build/Vein-VERSION-linux-x86_64.tar.gz for computers without the tools. Needs what build-linux.sh needs. The system it is built on decides how old
# the systems may be that run it: `readelf -V build/vein` names the newest glibc it asks for.
set -eu
cd "$(dirname "$0")/.."
sh scripts/build-linux.sh
version=$(sed -n 's/^ *version: "\(.*\)"/\1/p' package.blood | head -1)
room=build/Vein
rm -rf build/Vein; mkdir -p "$room/bin" "$room/lib" "$room/licences"
cp build/vein "$room/bin/vein"
# The one library that no distribution brings. All others come from the system, because they have to fit its desktop and its drivers.
wgpu=$(ldd build/vein | sed -n 's/.*libwgpu_native.so => \([^ ]*\).*/\1/p')
[ -f "$wgpu" ] || { echo "libwgpu_native.so was not found"; exit 1; }
cp "$wgpu" "$room/lib/libwgpu_native.so"
# The program looks for it in /usr/local/lib. The place beside itself has exactly as many letters.
python3 - "$room/bin/vein" <<'P'
import sys
old, new = b"\0/usr/local/lib\0", b"\0$ORIGIN/../lib\0"
data = open(sys.argv[1], "rb").read()
if data.count(old) != 1:
    sys.exit("The place of the library stands %d times in the program" % data.count(old))
open(sys.argv[1], "wb").write(data.replace(old, new))
P
readelf -d "$room/bin/vein" | grep -q 'R.*PATH.*\[$ORIGIN/../lib\]' || { echo "The program does not look beside itself"; exit 1; }
cp src/platform/linux/vein.png "$room/"
cp scripts/linux-install.sh "$room/install.sh"; cp scripts/linux-read-me.txt "$room/Read me first.txt"
cp LICENSE "$room/licences/Vein.txt"; cp src/dev/words-licence.txt "$room/licences/Word list.txt"
cp src/platform/linux/symbols-licence.txt "$room/licences/Symbols.txt"; cp src/platform/linux/wgpu-licence.txt "$room/licences/wgpu-native.txt"
blood=$(dirname "$(readlink -f "$(command -v blood)")")
for name in LICENSE THIRD-PARTY-NOTICES.md UNICODE-LICENSE.txt; do
    found=; for place in "$blood" "$blood/.."; do [ -z "$found" ] && [ -f "$place/$name" ] && found="$place/$name"; done
    [ -n "$found" ] || { echo "$name of Blood was not found"; exit 1; }
    cp "$found" "$room/licences/Blood $name"
done
chmod 755 "$room/bin/vein" "$room/install.sh"
tar --owner=0 --group=0 --numeric-owner -czf "build/Vein-$version-linux-x86_64.tar.gz" -C build Vein
echo "Packed build/Vein-$version-linux-x86_64.tar.gz"
