#!/bin/sh
# Checks the readings of the system monitor: on Mac against the system itself, and the Linux files against made-up /proc and /sys folders.
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d "${TMPDIR:-/tmp}/vein-test.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
if [ "$(uname -s)" = Darwin ]; then
    clang -fobjc-arc -Wall -Wextra -Werror scripts/monitor-probe-mac.m src/platform/mac/monitor.m src/platform/mac/processes.m -framework AppKit -framework IOKit -o "$tmp/monitor"
    if ! "$tmp/monitor" > "$tmp/said"; then cat "$tmp/said"; exit 1; fi
    echo "Monitor readings passed: $(grep -c '^ok' "$tmp/said") checks"
fi

root="$tmp/root"
mkdir -p "$root/proc/net" "$root/proc/42" "$root/proc/43" "$root/sys/class/drm/card0/device" "$root/sys/class/drm/card0-DP-1" "$root/sys/class/thermal/thermal_zone0" \
    "$root/sys/class/power_supply/BAT0" "$root/sys/class/power_supply/mouse" "$root/sys/class/power_supply/BAT1" "$root/proc/2"
printf 'cpu  9 9 9 9\ncpu0 100 1 50 800 20 3 2 4 0 0\ncpu1 10 0 5 900 0 0 0 0 0 0\nintr 5\n' > "$root/proc/stat"
echo '1.25 0.90 0.80 1/200 4242' > "$root/proc/loadavg"
echo '3600.55 7000.00' > "$root/proc/uptime"
printf 'MemTotal:       1000 kB\nMemFree:         100 kB\nMemAvailable:    400 kB\nCached:          250 kB\nSwapTotal:       500 kB\nSwapFree:        450 kB\nAnonPages:       300 kB\n' > "$root/proc/meminfo"
printf 'Inter-| Receive\n face |bytes\n    lo: 999 1 0 0 0 0 0 0 999 1 0 0 0 0 0 0\n  eth0: 5000 1 0 0 0 0 0 0 700 1 0 0 0 0 0 0\n  tun0: 5 1 0 0 0 0 0 0 7 1 0 0 0 0 0 0\n' > "$root/proc/net/dev"
printf '/dev/sda1 / ext4 rw 0 0\n/dev/sda1 /again ext4 rw 0 0\nserver:/x /net nfs rw 0 0\n/dev/loop1 / squashfs ro 0 0\n' > "$root/proc/mounts"
echo '42 (odd ) name) S 1 42 42 0 -1 4194304 10 0 0 0 150 50 0 0 20 0 1 0 777 1000000 25 0 0' > "$root/proc/42/stat"
ln -s "/usr/bin/odd (deleted)" "$root/proc/42/exe"
echo '2 (kworker/0:1) S 1 0 0 0 -1 4194304 10 0 0 0 1 5 0 0 20 0 1 0 7 0 0 0 0' > "$root/proc/2/stat"
: > "$root/proc/43/stat"
# Another one of the group that 42 leads.
mkdir "$root/proc/44"
echo '44 (child) S 42 42 42 0 -1 4194304 10 0 0 0 1 5 0 0 20 0 1 0 778 1000000 7 0 0' > "$root/proc/44/stat"
echo 37 > "$root/sys/class/drm/card0/device/gpu_busy_percent"
echo 1048576 > "$root/sys/class/drm/card0/device/mem_info_vram_used"
echo cpu-thermal > "$root/sys/class/thermal/thermal_zone0/type"
echo 45500 > "$root/sys/class/thermal/thermal_zone0/temp"
( cd "$root/sys/class/power_supply/BAT0"; echo Battery > type; echo Discharging > status; echo 80 > capacity; echo 12 > cycle_count; echo 9000000 > energy_full; echo 10000000 > energy_full_design; echo 6500000 > power_now )
( cd "$root/sys/class/power_supply/BAT1"; echo Battery > type; echo Full > status; echo 20 > capacity; echo 9 > cycle_count; echo 3000000 > energy_full; echo 5000000 > energy_full_design; echo 0 > power_now )
( cd "$root/sys/class/power_supply/mouse"; echo Battery > type; echo Device > scope; echo 5 > capacity )
clang -std=gnu11 -Wall -Wextra -Werror -DVEIN_ROOT="\"$root\"" scripts/monitor-probe.c -o "$tmp/linux"
"$tmp/linux" > "$tmp/said"
ticks=$(getconf CLK_TCK)
page=$(getconf PAGESIZE)
for want in "core	160	980" "core	15	915" "load	1.25" "up	3601" "memory	1024000	614400	307200	0	0	256000	51200	0" "network	eth0	5000	700	0" "graphics	Graphics	37	1048576" \
    "warm	cpu-thermal	4550" "battery	65	0	12	80	-1	6500" "42	777	$((200 * (1000000000 / ticks)))	$((25 * page))	/usr/bin/odd	odd ) name" "family	$((32 * page))	0"; do
    grep -qxF "$want" "$tmp/said" || { echo "FAIL Linux readings: no line $want"; cat "$tmp/said"; exit 1; }
done
[ "$(grep -c '^disk' "$tmp/said")" = 1 ] && [ "$(grep -c '^battery' "$tmp/said")" = 1 ] && [ "$(grep -c kworker "$tmp/said")" = 0 ] && [ "$(grep -c '^network' "$tmp/said")" = 1 ] || { echo "FAIL Linux readings: something counted twice"; cat "$tmp/said"; exit 1; }
echo "Linux readings passed on made-up folders"
