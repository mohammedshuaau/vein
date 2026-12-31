#!/bin/sh
# Checks the native code of the dashboard on Mac: scripts/day-probe-mac.m
set -eu
cd "$(dirname "$0")/.."
[ "$(uname -s)" = Darwin ] || exit 0
tmp=$(mktemp -d "${TMPDIR:-/tmp}/vein-test.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
clang -fobjc-arc -Wall -Wextra -Werror -Isrc/platform/mac scripts/day-probe-mac.m -framework AppKit -framework QuartzCore -o "$tmp/probe"
perl -e 'alarm 30; exec @ARGV' "$tmp/probe" > "$tmp/said" || { cat "$tmp/said"; exit 1; }
echo "Dashboard passed: $(grep -c '^ok' "$tmp/said") checks"
