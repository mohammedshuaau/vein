#!/bin/bash
# @vein.title Disk Space
# @vein.mode inline
# @vein.icon 💾
# @vein.description Free space on this disk
df -h "$HOME" | awk 'NR == 2 { print $4 " free of " $2 }'
