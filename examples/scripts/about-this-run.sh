#!/bin/bash
# Written with Raycast's header on purpose: both names work.
# @raycast.schemaVersion 1
# @raycast.title About This Run
# @raycast.mode fullOutput
# @raycast.packageName Examples
printf 'Vein:    %s\nDark:    %s\nFolder:  %s\n\n' "$VEIN_VERSION" "$VEIN_DARK" "$PWD"
printf '\033[32mColour codes are removed.\033[0m\n'
for tool in python3 node ruby php; do printf '%-8s %s\n' "$tool" "$(command -v "$tool" || echo 'not installed')"; done
