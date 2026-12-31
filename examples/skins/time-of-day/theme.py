#!/usr/bin/env python3
"""Dynamic Vein theme (Python): shifts Vein's palette and mood across the day.

Reads VEIN_HOUR (0..23) and prints one JSON Skin object on stdout.
Runs in an isolated process with no environment secrets and a 2-second limit.
"""
import json
import os

hour = int(os.environ.get("VEIN_HOUR", "12"))

if 6 <= hour < 12:
    # Crisp sunrise amber & rose
    solid, low, accent, pick, rim = "#291E2E", "#1A1525", "#FB923C", "#FB923C24", "#FB923C48"
    l_solid, l_low, l_accent, l_pick = "#FFF8F1", "#FDECE0", "#EA580C", "#EA580C20"
elif 12 <= hour < 18:
    # Clear daylight ocean cyan
    solid, low, accent, pick, rim = "#132234", "#0E1726", "#38BDF8", "#38BDF824", "#38BDF848"
    l_solid, l_low, l_accent, l_pick = "#F2FAFF", "#E2F2FE", "#0284C7", "#0284C720"
elif 18 <= hour < 22:
    # Sunset twilight violet & coral
    solid, low, accent, pick, rim = "#241736", "#160F26", "#F472B6", "#F472B626", "#F472B648"
    l_solid, l_low, l_accent, l_pick = "#FFF5FA", "#F5E9FE", "#DB2777", "#DB277720"
else:
    # Deep midnight indigo & starlight gold
    solid, low, accent, pick, rim = "#0F1224", "#080A16", "#FACC15", "#FACC1522", "#FACC1544"
    l_solid, l_low, l_accent, l_pick = "#F5F7FF", "#E8ECFA", "#4F46E5", "#4F46E520"

skin = {
    "name": "Time of Day",
    "author": "Vein",
    "glass": "none",
    "layout": "floating",
    "corners": "rounded",
    "tile_style": "pills",
    "gradient_angle": "horizontal",
    "accent_bar": True,
    "border_w": 1.5,
    "row_gap": 5,
    "radius": 24,
    "pick_radius": 12,
    "dark": {
        "solid": solid,
        "solid_low": low,
        "accent": accent,
        "pick": pick,
        "rim": rim,
    },
    "light": {
        "solid": l_solid,
        "solid_low": l_low,
        "accent": l_accent,
        "pick": l_pick,
        "rim": l_accent + "44",
    },
}

print(json.dumps(skin))
