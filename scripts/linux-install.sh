#!/bin/sh
# Puts Vein into the menu of apps of this user, or takes it out again with `./install.sh remove`. Needs no rights. In a terminal it also offers a shortcut.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
home=${HOME:?}
app="$home/.local/opt/vein"
apps="${XDG_DATA_HOME:-$home/.local/share}/applications"
# The desktop's portal only gives a shortcut to a program that has a file with this very name.
menu="$apps/app.vein.launcher.desktop"
desk=":${XDG_CURRENT_DESKTOP:-}:"

# GNOME keeps shortcuts for commands as a list of places, and Cinnamon as a list of names. Vein's own is called `vein` in both.
gnome=org.gnome.settings-daemon.plugins.media-keys
gnome_at=/org/gnome/settings-daemon/plugins/media-keys/custom-keybindings
cinnamon=org.cinnamon.desktop.keybindings
cinnamon_at=/org/cinnamon/desktop/keybindings/custom-keybindings
use() {
    case "$1" in
    gnome) schema=$gnome; list=custom-keybindings; one=$gnome.custom-keybinding; own="$gnome_at/vein/" ;;
    cinnamon) schema=$cinnamon; list=custom-list; one=$cinnamon.custom-keybinding; own=vein ;;
    esac
    command -v gsettings > /dev/null 2>&1 && there=$(gsettings get "$schema" "$list" 2> /dev/null)
}
place_of() { case "$1" in /*) echo "$1" ;; *) echo "$cinnamon_at/$1/" ;; esac; }
# Whether a shortcut is Alt-Shift-Space, in whatever order and spelling.
is_ours() { [ "$(printf '%s' "$1" | tr -d "[]' " | sed 's/^@as//' | tr '[:upper:]' '[:lower:]' | sed 's/<mod1>/<alt>/; s/^<shift><alt>/<alt><shift>/')" = "<alt><shift>space" ]; }

# Writes the shortcut beside those that are there. 1 when the keys belong to another command.
add_shortcut() {
    use "$1" || return 2
    case "$there" in *"'$own'"*) echo "The shortcut for Vein is there already."; return 0 ;; esac
    for other in $(printf '%s' "$there" | sed 's/^@as//' | tr -d "[]',"); do
        is_ours "$(gsettings get "$one:$(place_of "$other")" binding 2> /dev/null)" || continue
        echo "Alt-Shift-Space already belongs to $(gsettings get "$one:$(place_of "$other")" name). It was left alone."
        return 1
    done
    keys="'<Alt><Shift>space'"
    [ "$1" = gnome ] || keys="[$keys]"
    at="$one:$(place_of "$own")"
    gsettings set "$at" name "'Vein'" && gsettings set "$at" command "'\"$app/bin/vein\" --show'" && gsettings set "$at" binding "$keys" || return 2
    case "$there" in "@as []" | "[]") new="['$own']" ;; *) new="${there%]}, '$own']" ;; esac
    gsettings set "$schema" "$list" "$new" || return 2
    echo "Alt-Shift-Space opens Vein now."
}

remove_shortcut() {
    use "$1" || return 0
    case "$there" in *"'$own'"*) ;; *) return 0 ;; esac
    new=$(printf '%s' "$there" | sed "s|, '$own'||; s|'$own', ||; s|'$own'||")
    [ "$new" != "[]" ] || new="@as []"
    gsettings set "$schema" "$list" "$new"
    for key in name command binding; do gsettings reset "$one:$(place_of "$own")" "$key"; done
    echo "The shortcut for Vein is gone too."
}

# Whether the desktop gives shortcuts to programs that ask for one. Vein then does that by itself, and a second one here would open and close it at once.
asks_itself() {
    command -v gdbus > /dev/null 2>&1 || return 1
    for face in org.freedesktop.portal.GlobalShortcuts org.freedesktop.host.portal.Registry; do
        gdbus call --session --timeout 5 --dest org.freedesktop.portal.Desktop --object-path /org/freedesktop/portal/desktop \
            --method org.freedesktop.DBus.Properties.Get "$face" version > /dev/null 2>&1 || return 1
    done
}

by_hand() {
    echo "For a shortcut, open the keyboard settings of your desktop, add one, and give it this command:"
    echo "  \"$app/bin/vein\" --show"
}

offer_shortcut() {
    # These read their shortcuts from a file that people write themselves.
    if [ -n "${SWAYSOCK:-}" ] || [ -n "${I3SOCK:-}" ] || case "$desk" in *:sway:* | *:i3:*) true ;; *) false ;; esac; then
        echo "For a shortcut, add this line to the settings of Sway or i3:"; echo "  bindsym Mod1+Shift+space exec \"$app/bin/vein\" --show"; return
    fi
    if [ -n "${HYPRLAND_INSTANCE_SIGNATURE:-}" ] || case "$desk" in *:Hyprland:*) true ;; *) false ;; esac; then
        echo "For a shortcut, add this line to the settings of Hyprland:"; echo "  bind = ALT SHIFT, space, exec, \"$app/bin/vein\" --show"; return
    fi
    kind=
    case "$desk" in *:X-Cinnamon:* | *:Cinnamon:*) kind=cinnamon ;; *:GNOME:* | *:Unity:* | *:Budgie:*) kind=gnome ;; esac
    if [ -n "$kind" ] && use "$kind"; then case "$there" in *"'$own'"*) echo "The shortcut for Vein is there already."; return ;; esac; fi
    if asks_itself; then
        echo "Start Vein once from the menu. Your desktop then asks you about the shortcut Alt-Shift-Space."
        return
    fi
    case "$desk" in *:KDE:*) echo "Open System Settings, Keyboard, Shortcuts, choose Add New, Command or Script, and give it this command:"; echo "  \"$app/bin/vein\" --show"; return ;; esac
    # Signs that mean something in a command are left to the person.
    case "$app" in *[\"\'\\\$\`]*) kind= ;; esac
    if [ -z "$kind" ] || ! use "$kind" || ! { [ -t 0 ] && [ -t 1 ]; }; then by_hand; return; fi
    printf 'Open Vein with Alt-Shift-Space? [Y/n] '
    read -r answer || answer=n
    case "$answer" in "" | [Yy]*) add_shortcut "$kind" || by_hand ;; *) by_hand ;; esac
}

if [ "${1:-}" = remove ]; then
    rm -rf "$home/.local/opt/vein"; rm -f "$menu" "$apps/vein.desktop"
    remove_shortcut gnome; remove_shortcut cinnamon
    login=${XDG_CONFIG_HOME:-$home/.config}/autostart/vein.desktop
    # Only the one that starts this copy.
    if grep -qF ".local/opt/vein/" "$login" 2>/dev/null; then rm -f "$login"; fi
    echo "Vein is gone. What it kept for you is still in ${XDG_DATA_HOME:-$home/.local/share}/vein"
    exit 0
fi
# Without it Vein would end at once, and say nothing.
if [ -r /proc/cpuinfo ] && ! grep -qw avx2 /proc/cpuinfo; then echo "The processor of this computer is too old for Vein: it needs AVX2, which most have since 2013."; exit 1; fi
[ -x "$here/bin/vein" ] || { echo "Unpack the whole archive first, and start install.sh from its folder."; exit 1; }
if [ "$here" != "$app" ]; then
    # The new one is whole before the old one goes, also while the old one runs.
    rm -rf "$app.new"; mkdir -p "$app.new"
    cp -R "$here/bin" "$here/lib" "$here/licences" "$here/vein.png" "$here/install.sh" "$app.new/"
    rm -rf "$app"; mv "$app.new" "$app"
fi
mkdir -p "$apps"
cat > "$menu" <<D
[Desktop Entry]
Type=Application
Name=Vein
Comment=Opens, finds and remembers things
Exec="$app/bin/vein" --show
Icon=$app/vein.png
Categories=Utility;
StartupNotify=false
StartupWMClass=vein
D
# Its name before 0.52. Both would show Vein twice.
rm -f "$apps/vein.desktop"
echo "Vein is in your menu of apps now."
offer_shortcut
