#!/bin/sh
# Checks what a screen reader gets from the running app, from outside it: names, states, the chosen line and what is announced. The screen
# reader itself stays off, and the keyboard is not taken. Exit code 3: whoever runs this may not read other apps, or there is no Mac.
set -eu
cd "$(dirname "$0")/.."
[ "$(uname -s)" = Darwin ] || { echo "Only on a Mac"; exit 3; }
[ -x build/vein ] || { echo "Build Vein first"; exit 1; }
tmp=$(mktemp -d "${TMPDIR:-/tmp}/vein-test.XXXXXXXX")
app=""
trap '[ -z "$app" ] || kill "$app" 2>/dev/null || true; rm -rf "$tmp"' EXIT
clang -fobjc-arc -Wall -Wextra -Werror scripts/reader-probe-mac.m -framework AppKit -framework ApplicationServices -o "$tmp/reader"

# hear NAME SECONDS SCRIPT: plays a script in a home of its own, and keeps what was announced and what the window held at the end.
hear() {
    mkdir -p "$tmp/$1-home"
    VEIN_READER=1 HOME="$tmp/$1-home" VEIN_PASTEBOARD="vein.test.reader.$1" VEIN_KEYCHAIN=memory perl -e 'alarm 40; exec @ARGV' build/vein --look "$3" 2>/dev/null &
    app=$!
    sleep 0.3
    code=0
    "$tmp/reader" "$app" "$2" > "$tmp/$1" || code=$?
    kill "$app" 2>/dev/null || true
    wait "$app" 2>/dev/null || true
    app=""
    [ "$code" = 0 ] || { cat "$tmp/$1"; exit "$code"; }
}

bad=0
done=0
check() { done=$((done + 1)); if grep -qE "$2" "$tmp/$3"; then echo "ok   $1"; else echo "NOT  $1"; bad=1; fi; }
never() { done=$((done + 1)); if grep -qE "$2" "$tmp/$3"; then echo "NOT  $1"; bad=1; else echo "ok   $1"; fi; }
tab=$(printf '\t')

# The first opening can come before anybody listens, so Vein is closed and opened again.
hear panel 11 "<wait>,<wait>,<wait>,<esc>,<wait>,<open>,<wait>,links:,<wait>,<key 63233>,<wait>,<menu>,<key 63233>,<esc>,zzqqy,<wait>,<esc>,<wait>,<wait>,<wait>,<wait>,<wait>,<wait>"
check "opening says where one is" "^said.*Vein\\. " panel
check "moving says the line and its place" "^said${tab}90${tab}GitHub.*2 of [0-9]+" panel
check "the action menu says its keys by name" "^said.*Actions, GitHub\\. Open, Return, 1 of " panel
check "nothing found is said" "^said.*Nothing found" panel
check "the search field can be reached and has a name" "AXTextField${tab}[^${tab}]+" panel
check "the way back to Home has a name" "AXButton${tab}Links Back to Home" panel
check "the chosen line is marked" "AXRow.*selected" panel
grep -c 'AXRow.*selected' "$tmp/panel" > "$tmp/many" || true
check "and only that one" '^1$' many
never "every button has a name" "AXButton${tab}${tab}${tab}" panel

hear settings 6 "<wait>,settings,<enter>,<wait>,<wait>,<wait>,<wait>,<wait>,<wait>,<wait>,<wait>,<wait>,<wait>"
check "a switch says that it is on" "AXButton${tab}Resume where I left off .* On" settings
check "a switch says that it is off" "AXButton${tab}Keep Vein open .* Off" settings
check "the open tab is told" "AXButton${tab}General Chosen" settings
check "a shortcut is said by its keys" "AXButton${tab}Open Vein. Change the shortcut, now Option Shift Space" settings
check "opening Settings says where one is and the shortcut" "^said.*Vein Settings, General\\. Opens with Option Shift Space" settings
never "every button of the settings has a name" "AXButton${tab}${tab}${tab}" settings
# Screens that need an extension, an AI or things already saved, drawn without a window.
mkdir -p "$tmp/still"
printf '%s\n' ext-list ext-detail ext-ask ext-loading polish-grid polish-form polish-win polish-clip polish-monitor polish-shelf polish-shots polish-sync-team \
    ai-chat ai-answer notes tools settings-provider settings-find settings-quick settings-tiles settings-clip auto auto-review home-all home-terminal more dev-output |
    HOME="$tmp/still" VEIN_KEYCHAIN=memory xargs -P 4 -I{} sh -c 'perl -e "alarm 20; exec @ARGV" build/vein --read {} > "$1/still-{}" 2>/dev/null || echo "{}"' - "$tmp" > "$tmp/nameless"
never "27 more screens have names for everything" "." nameless
[ "$bad" = 0 ] || { echo "--- what was heard"; cat "$tmp/panel" "$tmp/settings" "$tmp/nameless"; exit 1; }
echo "Screen reader passed: $done checks"
