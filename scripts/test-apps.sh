#!/bin/sh
# Checks the native code of the app manager. On Mac everything it removes is on a small disk of its own, so the user's Trash is not used.
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d "${TMPDIR:-/tmp}/vein-test.XXXXXXXX")
disk="$tmp/disk"
trap '[ ! -d "$disk" ] || hdiutil detach "$disk" -force >/dev/null 2>&1 || true; rm -rf "$tmp"' EXIT
if [ "$(uname -s)" = Darwin ]; then
    clang -fobjc-arc -Wall -Wextra -Werror scripts/apps-probe-mac.m src/platform/mac/apps.m -framework AppKit -framework CoreServices -framework Security -o "$tmp/probe"
    hdiutil create -size 8m -fs APFS -volname VeinTest "$tmp/disk.dmg" >/dev/null
    mkdir "$disk"
    hdiutil attach "$tmp/disk.dmg" -nobrowse -mountpoint "$disk" >/dev/null
    if ! "$tmp/probe" "$(cd "$disk" && pwd -P)" > "$tmp/said"; then cat "$tmp/said"; exit 1; fi
    echo "App manager passed: $(grep -c '^ok' "$tmp/said") checks"
fi

root="$tmp/root"
mkdir -p "$root/etc/xdg/autostart" "$tmp/home/.config/autostart"
printf '[Desktop Entry]\nName=Orchid\tx\nExec=/usr/bin/orchid --quiet\n[Other]\nName=Wrong\n' > "$tmp/home/.config/autostart/orchid.desktop"
printf '[Desktop Entry]\nName=Off\nExec=off\nX-GNOME-Autostart-enabled=false\n' > "$root/etc/xdg/autostart/off.desktop"
# Changed or hidden by the user, so the one of the system does not count.
printf '[Desktop Entry]\nName=Mine\nExec=mine\nHidden=true\n' > "$tmp/home/.config/autostart/same.desktop"
printf '[Desktop Entry]\nName=Theirs\nExec=theirs\n' > "$root/etc/xdg/autostart/same.desktop"
mkfifo "$root/etc/xdg/autostart/pipe.desktop"
echo 'Name=x' > "$root/etc/xdg/autostart/readme.txt"
clang -std=gnu11 -Wall -Wextra -Werror -DVEIN_ROOT="\"$root\"" -Isrc/platform/linux scripts/apps-probe.c -o "$tmp/linux"
env -u XDG_CONFIG_HOME -u XDG_CONFIG_DIRS "$tmp/linux" "$tmp/home" "/bin/sleep (deleted)" > "$tmp/said"
tab=$(printf '\t')
for want in "0${tab}1${tab}Orchid x${tab}/usr/bin/orchid --quiet${tab}$tmp/home/.config/autostart/orchid.desktop" "1${tab}2${tab}Off${tab}off${tab}$root/etc/xdg/autostart/off.desktop" "0${tab}2${tab}Mine${tab}mine${tab}$tmp/home/.config/autostart/same.desktop" "end 0 1 1" "first -1 gone 0"; do
    grep -qxF "$want" "$tmp/said" || { echo "FAIL Linux app manager: no line $want"; cat "$tmp/said"; exit 1; }
done
[ "$(wc -l < "$tmp/said")" -eq 5 ] || { echo "FAIL Linux app manager: too many lines"; cat "$tmp/said"; exit 1; }
echo "Linux app manager passed on made-up folders"
