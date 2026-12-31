#!/bin/sh
# Checks the native code that reads the app in front: scripts/moment-probe-mac.m on a Mac, and that the Linux file compiles.
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d "${TMPDIR:-/tmp}/vein-test.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
cc -std=gnu11 -Wall -Wextra -Werror -Isrc/platform/linux -c src/platform/linux/moment.c -o "$tmp/linux.o"
[ "$(uname -s)" = Darwin ] || { echo "App in front passed: the file for Linux compiles"; exit 0; }
clang -fobjc-arc -Wall -Wextra -Werror -Isrc/platform/mac scripts/moment-probe-mac.m -framework AppKit -framework ApplicationServices -o "$tmp/probe"
code=0
perl -e 'alarm 40; exec @ARGV' "$tmp/probe" > "$tmp/said" || code=$?
[ $code = 0 ] || { cat "$tmp/said"; exit $code; }
echo "App in front passed: $(grep -c '^ok' "$tmp/said") checks"
