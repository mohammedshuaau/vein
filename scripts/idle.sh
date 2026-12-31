#!/bin/sh
# How much processor time the running, hidden Vein uses in ten seconds. It should be 0.00.
# Do not open Vein while this runs.
set -eu
pid=${1:-$(pgrep -f '/Vein[.]app/Contents/MacOS/Vein$' || true)}
case "$pid" in
    ''|*[!0-9]*) echo "Pass one hidden Vein PID to scripts/idle.sh" >&2; exit 2 ;;
esac
seconds() {
    ps -o time= -p "$pid" | awk -F: '
        NF == 2 { print $1 * 60 + $2; found=1 }
        NF == 3 { print $1 * 3600 + $2 * 60 + $3; found=1 }
        END { if (!found) exit 1 }'
}
before=$(seconds)
sleep 10
after=$(seconds)
awk -v a="$before" -v b="$after" 'BEGIN { used = b - a; printf "%.2f s in 10 s\n", used; exit (used != 0) }'
