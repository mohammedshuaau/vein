#!/bin/sh
# Checks the parts of the Mac that need a permission or a person: keywords in other apps, the question for a password, dictation, dragging out and tabs of a browser.
# Stand-ins take the place of whatever would ask for a permission. Nothing here hears a key or a sound of the user, asks a browser, or takes the keyboard.
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d "${TMPDIR:-/tmp}/vein-test.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
cc -std=c11 -Wall -Wextra -Werror -g -fsanitize=undefined -fno-sanitize-recover=undefined scripts/keys-probe.c -o "$tmp/keys"
# The compiler's own watch over memory hangs at the start on macOS 26. This one of the system ends a program that reads or writes past its memory.
guard=/usr/lib/libgmalloc.dylib
[ "$(uname -s)" = Darwin ] || guard=
MALLOC_FILL_SPACE=1 perl -e 'alarm 60; $ENV{DYLD_INSERT_LIBRARIES} = shift if $ARGV[0] =~ /dylib/; exec @ARGV' $guard "$tmp/keys" > "$tmp/said" 2>"$tmp/guard" || { cat "$tmp/said"; exit 1; }
[ "$(uname -s)" = Darwin ] || { echo "Keywords passed: $(grep -c '^ok' "$tmp/said") checks"; exit 0; }
for part in 1 2 3 4 5; do
  clang -fobjc-arc -Wall -Wextra -Werror -mmacosx-version-min=15.0 -g -fsanitize=undefined -fno-sanitize-recover=undefined -DPART=$part -Isrc/platform/mac scripts/parts-probe-mac.m \
    -framework AppKit -framework ApplicationServices -framework Carbon -framework CoreServices -framework QuartzCore -o "$tmp/part$part"
  code=0
  perl -e 'alarm 30; exec @ARGV' "$tmp/part$part" > "$tmp/one" 2>&1 || code=$?
  cat "$tmp/one" >> "$tmp/said"
  [ $code = 0 ] || { echo "Part $part ended with $code"; cat "$tmp/one"; exit 1; }
done
[ "${1:-}" = --all ] && cat "$tmp/said"
echo "Parts of the Mac passed: $(grep -c '^ok' "$tmp/said") checks"
