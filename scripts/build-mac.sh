#!/bin/sh
# Builds Vein.app in the project folder.
set -eu
cd "$(dirname "$0")/.."
PATH="$HOME/.blood/bin:$PATH"
mkdir -p build/icon.iconset
# Build beside the live files so neither the CLI nor the app is overwritten in place.
stage=$(mktemp -d build/vein-stage.XXXXXXXX)
bundle="$stage/Vein.app"
blood build -o "$stage/vein"
mv "$stage/vein" build/vein
./build/vein --shot icon build/icon.png
for s in 16 32 128 256 512; do
  sips -z $s $s build/icon.png --out "build/icon.iconset/icon_${s}x${s}.png" >/dev/null
  d=$((s * 2))
  sips -z $d $d build/icon.png --out "build/icon.iconset/icon_${s}x${s}@2x.png" >/dev/null
done
mkdir -p "$bundle"/Contents/MacOS "$bundle"/Contents/Resources
iconutil -c icns build/icon.iconset -o "$bundle"/Contents/Resources/Vein.icns
cp build/vein "$bundle"/Contents/MacOS/Vein
cp LICENSE src/dev/words-licence.txt "$bundle"/Contents/Resources/
cat > "$bundle"/Contents/Info.plist <<'P'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleName</key><string>Vein</string>
  <key>CFBundleIdentifier</key><string>app.vein.launcher</string>
  <key>CFBundleExecutable</key><string>Vein</string>
  <key>CFBundleIconFile</key><string>Vein</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>0.52.0</string>
  <key>CFBundleVersion</key><string>63</string>
  <key>CFBundleURLTypes</key><array><dict>
    <key>CFBundleURLName</key><string>app.vein.launcher.url</string>
    <key>CFBundleURLSchemes</key><array><string>vein</string></array>
  </dict></array>
  <key>LSMinimumSystemVersion</key><string>15.0</string>
  <key>LSUIElement</key><true/>
  <key>NSHighResolutionCapable</key><true/>
  <key>NSAppleEventsUsageDescription</key><string>Vein asks the system to change its look, empty the Trash, sleep, restart and log out, when you choose that.</string>
  <key>NSLocalNetworkUsageDescription</key><string>Vein connects to the machines you choose, such as a server at home.</string>
  <key>NSMicrophoneUsageDescription</key><string>Vein writes down what you say, when you choose Dictation. The sound stays on this Mac.</string>
  <key>NSSpeechRecognitionUsageDescription</key><string>Vein turns what you say into words on this Mac. Nothing is sent to Apple or anyone else.</string>
</dict></plist>
P
# Without these rights the system refuses every Apple event and the microphone to a signed app, and does not even ask.
codesign --force --options runtime --entitlements scripts/vein.entitlements --sign - "$bundle"
codesign --verify --strict "$bundle"
python3 scripts/swap-mac.py "$bundle"
echo "Built Vein.app"
