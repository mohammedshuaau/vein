#!/bin/sh
# Checks the native code for other machines. The call that wakes a computer goes only to this one.
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d "${TMPDIR:-/tmp}/vein-test.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
check() { "$tmp/probe" > "$tmp/said" || { cat "$tmp/said"; exit 1; }; echo "$1 passed: $(grep -c '^ok' "$tmp/said") checks"; }
if [ "$(uname -s)" = Darwin ]; then
    clang -fobjc-arc -Wall -Wextra -Werror -x objective-c -DSOURCE='"../src/platform/mac/remote.m"' scripts/remote-probe.c -framework Foundation -o "$tmp/probe"
    check "Other machines"
    other=-DOTHER_SYSTEM
fi
clang -std=gnu11 -Wall -Wextra -Werror -Isrc/platform/linux ${other:-} -DSOURCE='"../src/platform/linux/remote.c"' scripts/remote-probe.c -o "$tmp/probe"
check "Linux other machines"
