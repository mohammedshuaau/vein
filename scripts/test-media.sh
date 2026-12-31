#!/bin/sh
# Checks the native code of the file tools on Mac, with files it makes itself.
set -eu
cd "$(dirname "$0")/.."
[ "$(uname -s)" = Darwin ] || exit 0
tmp=$(mktemp -d "${TMPDIR:-/tmp}/vein-test.XXXXXXXX")
trap 'chmod -R u+w "$tmp"; rm -rf "$tmp"' EXIT
clang -fobjc-arc -Wall -Wextra -Werror scripts/media-probe-mac.m src/platform/mac/media.m src/platform/mac/documents.m -framework AppKit -framework ImageIO -framework PDFKit -framework Vision -o "$tmp/probe"
mkdir "$tmp/files"
if ! perl -e 'alarm 60; exec @ARGV' "$tmp/probe" "$tmp/files" > "$tmp/said"; then cat "$tmp/said"; exit 1; fi
echo "File tools passed: $(grep -c '^ok' "$tmp/said") checks"
