#!/bin/sh
# Saves and restores the windows of a small program of its own. It opens two windows behind the others for about a second.
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d "${TMPDIR:-/tmp}/vein-test.XXXXXXXX")
app="$tmp/VeinSpacesTest.app/Contents"
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$app/MacOS"
cat > "$app/Info.plist" <<'PLIST'
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>app.vein.test.spaces</string>
<key>CFBundleExecutable</key><string>Probe</string>
<key>CFBundlePackageType</key><string>APPL</string>
</dict></plist>
PLIST
clang -fobjc-arc -Wall -Wextra -Werror -Isrc/platform/mac scripts/spaces-probe-mac.m -framework AppKit -framework ApplicationServices -o "$app/MacOS/Probe"
if ! perl -e 'alarm 20; exec @ARGV' "$app/MacOS/Probe" > "$tmp/said"; then cat "$tmp/said"; exit 1; fi
echo "Window places passed: $(grep -c '^ok' "$tmp/said") checks"
