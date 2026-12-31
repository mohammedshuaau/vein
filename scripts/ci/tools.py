#!/usr/bin/env python3
"""Fetches the tools that GitHub's computers lack, and refuses every file that is not exactly the one we know.

  tools.py blood FOLDER    the version of Blood that package.blood names, for this system
  tools.py wgpu FOLDER     the library that draws Vein's windows on Linux

A new version of Blood needs its checksums in checksums.txt first. They stand in SHA256SUMS.txt of its release.
"""
import hashlib
import platform
import re
import sys
import tarfile
import urllib.request
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
KNOWN = {name: digest for digest, name in (line.split() for line in (HERE / "checksums.txt").read_text().splitlines() if line.strip())}
WGPU = "https://github.com/gfx-rs/wgpu-native/releases/download/v29.0.1.1/wgpu-linux-x86_64-release.zip"


def blood() -> str:
    version = re.search(r'toolchain: "([^"]+)"', (HERE.parent.parent / "package.blood").read_text(encoding="utf-8"))[1]
    kind = {"Darwin": "macos-arm64.tar.gz", "Linux": "linux-x86_64.tar.gz", "Windows": "windows-x86_64.zip"}[platform.system()]
    return f"https://github.com/anomalyco/blood/releases/download/v{version}/blood-{version}-{kind}"


def fetch(url: str, room: Path) -> None:
    name = url.rsplit("/", 1)[1]
    if name not in KNOWN:
        sys.exit(f"{name} has no line in scripts/ci/checksums.txt")
    room.mkdir(parents=True, exist_ok=True)
    file = room / name
    with urllib.request.urlopen(url, timeout=120) as far:
        file.write_bytes(far.read())
    found = hashlib.sha256(file.read_bytes()).hexdigest()
    if found != KNOWN[name]:
        file.unlink()
        sys.exit(f"{name} is not the file we know: {found}")
    if name.endswith(".zip"):
        with zipfile.ZipFile(file) as pack:
            pack.extractall(room)
    else:
        with tarfile.open(file) as pack:
            pack.extractall(room, filter="data")
    file.unlink()
    print(f"{name} is in {room}")


if len(sys.argv) != 3 or sys.argv[1] not in ("blood", "wgpu"):
    sys.exit(__doc__)
fetch(blood() if sys.argv[1] == "blood" else WGPU, Path(sys.argv[2]))
