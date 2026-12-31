#!/usr/bin/env python3
"""A rebuilt bundle must leave the previous executable intact for already-running processes."""
import os
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parent.parent
bundle = root / "Vein.app"
binary = bundle / "Contents/MacOS/Vein"
with binary.open("rb") as previous:
    before = previous.read()
    subprocess.run([root / "scripts/build-mac.sh"], cwd=root, check=True)
    previous.seek(0)
    if os.path.samestat(os.fstat(previous.fileno()), binary.stat()) or previous.read() != before:
        raise SystemExit("Rebuild reused or changed the active executable")
subprocess.run(["codesign", "--verify", "--strict", bundle], check=True)
print("Previous executable unchanged and replacement signature verified")
