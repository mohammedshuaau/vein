#!/bin/sh
# Builds Vein and a portable AppDir bundle on Linux. Needs Blood 0.0.29, Clang 19 or newer, wgpu-native 29 in /usr/local, and on Ubuntu:
# libwayland-dev libxcb1-dev libxcb-randr0-dev libxkbcommon-dev libharfbuzz-dev libfreetype-dev libfontconfig-dev mesa-vulkan-drivers
set -eu
cd "$(dirname "$0")/.."
rm -f build/Vein.AppDir/usr/share/applications/vein.desktop
mkdir -p build/Vein.AppDir/usr/bin build/Vein.AppDir/usr/share/applications build/Vein.AppDir/usr/share/doc/vein
# Blood 0.0.22 could not compile its own windows for Linux without this: it switched off inline assembly, which they need. Since 0.0.28 it builds without it too.
real="${BLOOD_CC:-clang}"
# The tests are run with this very wrapper as BLOOD_CC. Wrapping it again would make it call itself for ever.
case "$real" in "$PWD/build/cc"|build/cc|./build/cc) real=clang ;; esac
cat > build/cc <<C
#!/bin/bash
a=(); for x in "\$@"; do [ "\$x" = -fno-gnu-inline-asm ] || a+=("\$x"); done; exec "$real" "\${a[@]}"
C
chmod +x build/cc
blood pkg fetch
BLOOD_CC="$PWD/build/cc" blood build -o build/vein
cp build/vein build/Vein.AppDir/usr/bin/vein
mkdir -p build/Vein.AppDir/usr/share/icons/hicolor/256x256/apps
cp src/platform/linux/vein.png build/Vein.AppDir/usr/share/icons/hicolor/256x256/apps/vein.png
cp LICENSE src/dev/words-licence.txt src/platform/linux/symbols-licence.txt build/Vein.AppDir/usr/share/doc/vein/
# The portal for shortcuts looks for a file with this very name.
cat > build/Vein.AppDir/usr/share/applications/app.vein.launcher.desktop <<'D'
[Desktop Entry]
Type=Application
Name=Vein
Comment=Opens, finds and remembers things
Exec=vein --show
Icon=vein
Categories=Utility;
StartupWMClass=vein
StartupNotify=false
D
echo "Built build/vein and build/Vein.AppDir"
