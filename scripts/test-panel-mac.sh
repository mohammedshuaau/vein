#!/bin/sh
# Interactive Mac check. Announce keyboard use first. Keep this instance separate from the one you use.
set -eu
cd "$(dirname "$0")/.."
[ "$(uname -s)" = Darwin ] || { echo "This fixture uses the Mac data folder and pasteboard." >&2; exit 1; }
umask 077
HOME=$(mktemp -d "${TMPDIR:-/tmp}/vein-panel.XXXXXXXX")
export HOME VEIN_PASTEBOARD=vein.test VEIN_KEYCHAIN=memory
settings="$HOME/Library/Application Support/Vein"
mkdir -p "$settings"
# Avoid prompting for Accessibility, searching real files or competing for the normal shortcut.
printf '%s\n' '{"asked_permissions":true,"files":false,"cmd":true,"ctrl":true,"shift":true,"opt":true,"key":90}' > "$settings/settings.json"
if [ "${1:-}" = filters ]; then
    mkdir -p "$HOME/Downloads"
    touch "$HOME/Downloads/Firefox.DMG" "$HOME/Downloads/Firefox.dmg.zip" "$HOME/Downloads/VS Code.dmg"
    printf '%s\n' '{"asked_permissions":true,"files":true,"find_index":true,"find_roots":["~/Downloads"],"cmd":true,"ctrl":true,"shift":true,"opt":true,"key":90}' > "$settings/settings.json"
fi
if [ "${1:-}" = launch ]; then
    HOME=$(cd "$HOME" && pwd -P)
    scripts/launch-fixture-mac.sh "$HOME"
fi
if [ "${1:-}" = automations ] || [ "${1:-}" = launch ]; then
    mkdir -p "$settings/automations" "$settings/scripts"
    cp examples/automations/demo.json "$settings/automations/"
    cp examples/automations/echo.py "$settings/scripts/"
fi
bundle="$HOME/VeinQA.app/Contents"
mkdir -p "$bundle/MacOS"
cp build/vein "$bundle/MacOS/VeinQA"
cat > "$bundle/Info.plist" <<'PLIST'
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>app.vein.paneltest</string>
<key>CFBundleExecutable</key><string>VeinQA</string>
<key>CFBundleName</key><string>VeinQA</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>LSUIElement</key><true/>
<key>NSAppleEventsUsageDescription</key><string>A test copy of Vein.</string>
</dict></plist>
PLIST
codesign --force --options runtime --entitlements scripts/vein.entitlements --sign - "$HOME/VeinQA.app"
echo "Test PID $$, temporary home $HOME"
exec "$bundle/MacOS/VeinQA" --show
