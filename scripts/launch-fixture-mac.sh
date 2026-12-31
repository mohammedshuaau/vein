#!/bin/sh
# Build a disposable local app only in an empty test Applications directory.
set -eu
cd "$(dirname "$0")/.."
base=${1:?Pass an isolated temporary home}
mkdir "$base/Applications"
bundle="$base/Applications/Orchid.app/Contents"
mkdir -p "$bundle/MacOS"
cat > "$bundle/Info.plist" <<'PLIST'
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>app.vein.test.orchid</string>
<key>CFBundleExecutable</key><string>Orchid</string>
<key>CFBundleName</key><string>Orchid</string>
<key>CFBundlePackageType</key><string>APPL</string>
</dict></plist>
PLIST
clang -fobjc-arc -Wall -Wextra -Werror scripts/launch-fixture.m -framework AppKit -o "$bundle/MacOS/Orchid"
codesign --force --sign - "$base/Applications/Orchid.app"
