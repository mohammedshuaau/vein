#!/bin/sh
# The workspace walkthrough with a real app that is opened, found and quit. The app comes to the front for a few seconds: say so first.
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d "${TMPDIR:-/tmp}/vein-test.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
app="$tmp/VeinFixture.app"
mkdir -p "$app/Contents/MacOS" "$tmp/home"
cat > "$app/Contents/Info.plist" <<'PLIST'
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>app.vein.test.space-fixture</string>
<key>CFBundleExecutable</key><string>VeinFixture</string>
<key>CFBundleName</key><string>VeinFixture</string>
<key>CFBundlePackageType</key><string>APPL</string>
</dict></plist>
PLIST
clang -fobjc-arc -Wall -Wextra -Werror scripts/space-fixture.m -framework AppKit -o "$app/Contents/MacOS/VeinFixture"
HOME="$tmp/home" VEIN_PASTEBOARD=vein.test VEIN_KEYCHAIN=memory VEIN_FIXTURE_APP="$app" perl -e 'alarm 60; exec @ARGV' build/vein --selftest-spaces
