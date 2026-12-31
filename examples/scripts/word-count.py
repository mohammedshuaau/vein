#!/usr/bin/env python3
# @vein.title Word Count
# @vein.mode compact
# @vein.icon 🔢
# @vein.description Counts words and letters
# @vein.argument1 { "type": "text", "placeholder": "Text" }
import sys

text = sys.argv[1]
print(f"{len(text.split())} words, {len(text)} characters")
