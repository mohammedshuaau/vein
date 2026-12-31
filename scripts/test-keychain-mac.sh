#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
dir=$(mktemp -d "${TMPDIR:-/tmp}/vein-test.XXXXXXXX")
trap 'rm -f "$dir/check"; rmdir "$dir"' EXIT
clang -Wall -Wextra -Werror -fobjc-arc scripts/keychain-probe-mac.m -framework AppKit -framework Security -framework LocalAuthentication -o "$dir/check"
"$dir/check"
