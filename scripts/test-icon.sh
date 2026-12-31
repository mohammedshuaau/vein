#!/bin/sh
# Checks Vein's own icon in the menu bar of a Mac, counted from outside the running app: hidden by its command, still hidden after a restart,
# shown again, and hidden by the switch in Settings. Exit code 3: whoever runs this may not read other apps, or there is no Mac.
set -eu
cd "$(dirname "$0")/.."
[ "$(uname -s)" = Darwin ] || { echo "Only on a Mac"; exit 3; }
[ -x build/vein ] || { echo "Build Vein first"; exit 1; }
tmp=$(mktemp -d "${TMPDIR:-/tmp}/vein-test.XXXXXXXX")
app=""
trap '[ -z "$app" ] || kill "$app" 2>/dev/null || true; rm -rf "$tmp"' EXIT
clang -fobjc-arc -Wall -Wextra -Werror scripts/reader-probe-mac.m -framework AppKit -framework ApplicationServices -o "$tmp/reader"
data="$tmp/home/Library/Application Support/Vein"
mkdir -p "$data"
# Keys that nobody uses, so that a running copy of Vein does not have them already.
free='"key":111,"cmd":true,"opt":true,"ctrl":true,"shift":true,"shortcuts":[],"icon_keys_given":true'
echo "{$free}" > "$data/settings.json"

# icons SCRIPT: plays it, and leaves in `n` how many icons there are afterwards. Not in a subshell, which could not end this script.
icons() {
    HOME="$tmp/home" VEIN_PASTEBOARD=vein.test.icon VEIN_KEYCHAIN=memory perl -e 'alarm 25; exec @ARGV' build/vein --look "$1,<wait>,<wait>,<wait>,<wait>,<wait>,<wait>,<wait>,<wait>" >/dev/null 2>&1 &
    app=$!
    code=0
    "$tmp/reader" "$app" 4 > "$tmp/said" || code=$?
    kill "$app" 2>/dev/null || true
    wait "$app" 2>/dev/null || true
    app=""
    [ "$code" = 0 ] || exit "$code"
    n=$(sed -n 's/^icons.//p' "$tmp/said")
}

bad=0
done=0
check() { icons "$3"; done=$((done + 1)); if [ "$2" = "$n" ]; then echo "ok   $1"; else echo "NOT  $1 (icons: $n)"; bad=1; fi; }
check "the icon is there at first" 1 "<wait>"
check "its command takes it away" 0 "hide or show,<wait>,<enter>"
check "it stays away after a restart" 0 "<wait>"
check "the command brings it back" 1 "hide or show,<wait>,<enter>"
check "the switch in Settings takes it away too" 0 "settings,<enter>,<wait>,<click 270 347>"
# That it stays while Vein has no keys of its own is a Blood test: a Mac gives the same keys to several programs, so it cannot be made to refuse.
[ "$bad" = 0 ] || exit 1
echo "Own icon passed: $done checks"
