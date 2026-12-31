#!/bin/sh
# Checks the native code of captures on Mac, with pictures it makes itself. It never captures or records the screen.
set -eu
cd "$(dirname "$0")/.."
[ "$(uname -s)" = Darwin ] || exit 0
tmp=$(mktemp -d "${TMPDIR:-/tmp}/vein-test.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
clang -fobjc-arc -Wall -Wextra -Werror scripts/shots-probe-mac.m src/platform/mac/shots.m src/platform/mac/film.m -framework AppKit -framework CoreImage -framework ImageIO -framework ApplicationServices -o "$tmp/probe"
mkdir "$tmp/files"
if ! perl -e 'alarm 40; exec @ARGV' "$tmp/probe" "$tmp/files" > "$tmp/said"; then cat "$tmp/said"; exit 1; fi
echo "Captures passed: $(grep -c '^ok' "$tmp/said") checks"
