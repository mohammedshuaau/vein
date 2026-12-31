#!/usr/bin/env bash
# Prepares Ubuntu 24.04 to build Vein: libraries, clang 19, wgpu-native and Blood. Building there lets the pack run on systems from 2024 on.
set -euo pipefail
cd "$(dirname "$0")/../.."
blood=$1
sudo apt-get update -qq
sudo apt-get install -y -qq --no-install-recommends clang-19 git make libwayland-dev libxcb1-dev libxcb-randr0-dev libxkbcommon-dev \
    libharfbuzz-dev libfreetype-dev libfontconfig-dev mesa-vulkan-drivers > /dev/null
room=$(mktemp -d)
python3 scripts/ci/tools.py wgpu "$room"
sudo cp -R "$room/lib" "$room/include" /usr/local/
sudo ldconfig
rm -rf "$room"
python3 scripts/ci/tools.py blood "$blood"
# Everything here calls it clang. GitHub's Ubuntu has an older one of that name, and /usr/local/bin comes before it. A plain link, because
# update-alternatives knows only one clang and would keep the older.
sudo ln -sf /usr/bin/clang-19 /usr/local/bin/clang
hash -r
clang --version | head -1
case "$(clang -dumpversion)" in 19.*) ;; *) echo "clang is not version 19"; exit 1 ;; esac
if [ -n "${GITHUB_PATH:-}" ]; then echo "$blood" >> "$GITHUB_PATH"; fi
