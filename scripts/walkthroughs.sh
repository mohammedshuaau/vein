#!/bin/sh
# The walkthroughs of the built app. They are in Python, so that they run on every system.
exec python3 "$(dirname "$0")/walkthroughs.py" "$@"
