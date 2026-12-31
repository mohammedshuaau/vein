#!/bin/sh
# Checks how Vein reads the clipboard on a Mac, on one of its own. The clipboard of whoever runs this is not touched.
set -eu
cd "$(dirname "$0")/.."
[ "$(uname -s)" = Darwin ] || { echo "Only on a Mac"; exit 3; }
tmp=$(mktemp -d "${TMPDIR:-/tmp}/vein-test.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
clang -fobjc-arc -Wall -Wextra -Werror scripts/clipboard-probe-mac.m src/platform/mac/keychain.m -framework AppKit -framework Security -framework LocalAuthentication -framework ImageIO -o "$tmp/probe"
VEIN_PASTEBOARD="vein.test.probe.$$" VEIN_KEYCHAIN=memory "$tmp/probe"
echo "Clipboard on the Mac passed"
