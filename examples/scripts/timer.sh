#!/bin/bash
# @vein.title Timer
# @vein.mode silent
# @vein.icon ⏱️
# @vein.description Waits, then tells you
# @vein.argument1 { "type": "text", "placeholder": "Seconds, up to 110" }
# These appear in the action menu (Command-K) and run the script with the given values:
# @vein.action1 { "title": "Wait 10 Seconds", "values": ["10"] }
# @vein.action2 { "title": "Wait a Minute", "values": ["60"] }
seconds="$1"
if ! [[ "$seconds" =~ ^[0-9]+$ ]] || (( seconds > 110 )); then echo "Give a number of seconds, up to 110" >&2; exit 1; fi
sleep "$seconds"
echo "$seconds seconds are over"
