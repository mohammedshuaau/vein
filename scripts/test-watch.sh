#!/bin/sh
# Exercise the actual notification adapters without launching a window.
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d "${TMPDIR:-/tmp}/vein-test.XXXXXXXX")
trap 'rm -f "$tmp/probe" "$tmp/launch" "$tmp/network" "$tmp/battery" "$tmp/webhook"; rmdir "$tmp"' EXIT
case $(uname -s) in
    Darwin) hook=src/platform/mac/webhook.m; set -- src/platform/mac/watch.m -fobjc-arc -framework AppKit ;;
    Linux) hook=src/platform/linux/webhook.c; set -- src/platform/linux/watch.c -pthread ;;
    *) echo "Run the native file watch walkthrough on this platform." >&2; exit 2 ;;
esac
clang -Wall -Wextra -Werror scripts/watch-probe.c "$@" -o "$tmp/probe"
"$tmp/probe"
clang -Wall -Wextra -Werror scripts/launch-probe.c -o "$tmp/launch"
"$tmp/launch"
if [ "$(uname -s)" = Darwin ]; then
    clang -Wall -Wextra -Werror -fobjc-arc scripts/network-probe-mac.m -framework AppKit -framework SystemConfiguration -o "$tmp/network"
    "$tmp/network"
    clang -Wall -Wextra -Werror -fobjc-arc scripts/battery-probe-mac.m -framework AppKit -framework IOKit -o "$tmp/battery"
    "$tmp/battery"
fi
shift
clang -Wall -Wextra -Werror scripts/webhook-probe.c "$hook" "$@" -o "$tmp/webhook"
python3 scripts/test-webhook.py "$tmp/webhook"
