#!/usr/bin/env bash
# `blood lint` must have nothing to say about our own code.
set -euo pipefail
cd "$(dirname "$0")/../.."
said=$(BLOOD_CC="$PWD/build/cc" blood lint 2>&1) || { echo "$said"; exit 1; }
if echo "$said" | grep -E '^src/[a-z_/]+\.blood|^vein\.'; then exit 1; fi
echo "Nothing to say"
