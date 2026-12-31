#!/usr/bin/env python3
"""Prints the text of a release: what CHANGELOG.md says about the version, and which file is for whom.

  release-notes.py            the text for the version in package.blood
  release-notes.py --version  only the number

Fails when the changelog says nothing about the version, so that no release goes out without words.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
version = re.search(r'^ *version: "(\d+\.\d+\.\d+)"', (ROOT / "package.blood").read_text(encoding="utf-8"), re.M)[1]
if sys.argv[1:] == ["--version"]:
    print(version)
    sys.exit()
part = re.search(rf"^## {re.escape(version)}\n(.*?)(?=^## |\Z)", (ROOT / "CHANGELOG.md").read_text(encoding="utf-8"), re.M | re.S)
if not part or not part[1].strip():
    sys.exit(f"CHANGELOG.md says nothing about {version}")
# Links in the changelog lead to files beside it.
said = re.sub(r"\]\((?!https?:|#)([^)]+)\)", rf"](https://github.com/mohammedshuaau/vein/blob/v{version}/\1)", part[1].strip())
print(f"""{said}

## Download

| Your computer | File |
|---|---|
| Mac with an Apple chip, macOS 15 or newer | `Vein-{version}-mac.zip` |
| Windows 11, Intel or AMD | `Vein-{version}-windows.zip` |
| Linux, Intel or AMD | `Vein-{version}-linux-x86_64.tar.gz` |

**These files are not signed**, so your Mac or Windows will warn you when you first open Vein. *Read me first* in each download says what to do then. You can also [build Vein yourself](https://github.com/mohammedshuaau/vein#build-it-yourself).

To check that a file was built here from this source: `gh attestation verify FILE --repo mohammedshuaau/vein`. The checksums are in `SHA256SUMS.txt`.""")
