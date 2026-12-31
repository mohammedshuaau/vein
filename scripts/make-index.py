#!/usr/bin/env python3
"""Writes the index.json of a folder that holds extensions and skins, with what `vein --check-extension` and `vein --check-skin` say about each.

  scripts/make-index.py FOLDER "NAME" ["NOTE"]

Look at every file before you publish the result: an index vouches for what it describes. Needs a build.
"""
import json
import os
import subprocess
import sys
from pathlib import Path

VEIN = Path(__file__).resolve().parent.parent / "build" / ("vein.exe" if os.name == "nt" else "vein")

# A JSON file with a name and one of these is a skin. Others are something else, such as data of an extension.
LOOKS = {"dark", "light", "glass", "layout", "bar_position", "corners", "font", "tile_style", "footer", "prompt", "accent_bar", "width", "row", "radius", "row_gap", "border_w", "bar_first", "kinds", "lines"}


def said(what: str, path: Path) -> dict:
    ran = subprocess.run([str(VEIN), what, str(path)], capture_output=True, text=True, encoding="utf-8")
    if ran.returncode:
        sys.exit(f"{path}: {ran.stderr.strip()}")
    return json.loads(ran.stdout)


def plain(entry: dict) -> dict:
    """Without what is empty anyway."""
    return {k: plain(v) if isinstance(v, dict) and k != "preview" else v for k, v in entry.items() if v not in ("", [], {}, None) and (k != "needs" or any(v.values()))}


def is_skin(path: Path) -> bool:
    try:
        read = json.loads(path.read_text(encoding="utf-8"))
    except ValueError:
        return False
    return isinstance(read, dict) and "name" in read and not LOOKS.isdisjoint(read)


def main(args: list[str]) -> None:
    if len(args) not in (2, 3):
        sys.exit(__doc__)
    root = Path(args[0]).resolve()
    extensions, skins = [], []
    for path in sorted(root.rglob("*.json")):
        inner = path.relative_to(root)
        if any(part.startswith(".") for part in inner.parts):
            continue
        if path.name == "vein.json":
            extensions.append(plain(said("--check-extension", path.parent) | {"path": inner.parent.as_posix()}))
        elif path.name == "theme.json":
            skins.append(plain(said("--check-skin", path.parent) | {"path": inner.parent.as_posix()}))
        elif not (path.parent / "vein.json").exists() and is_skin(path):
            skins.append(plain(said("--check-skin", path) | {"path": inner.as_posix()}))
    index = {"format": "vein-index-v1", "name": args[1], "note": args[2] if len(args) > 2 else "", "extensions": extensions, "skins": skins}
    (root / "index.json").write_text(json.dumps(plain(index), indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"{len(extensions)} extensions, {len(skins)} skins")


if __name__ == "__main__":
    main(sys.argv[1:])
