#!/usr/bin/env python3
"""Builds and runs scripts/windows-probe.c, windows-probe-more.c and windows-probe-parts.c on Windows, in a session with a desktop. Needs clang and the
paths of Visual Studio, as scripts/build-win.ps1 does. The two halves can run apart: --build FOLDER, then the files themselves, in an empty folder.
`windows-probe-parts.exe desk` takes the keyboard and the pointer, so nothing here runs it.
"""
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LIBS = ["ws2_32", "bcrypt", "iphlpapi", "user32", "shell32", "dwmapi", "advapi32", "powrprof", "psapi", "ole32", "uuid", "windowscodecs", "version", "pathcch", "gdi32", "shlwapi", "uxtheme", "d2d1", "dwrite"]


def build(folder: Path) -> int:
    parts = [str(p) for p in sorted((ROOT / "src" / "platform" / "win").glob("*.c"))]
    failed = 0
    for name in ["windows-probe", "windows-probe-more", "windows-probe-parts"]:
        # Otherwise the one from before runs when this one cannot be built.
        (folder / f"{name}.exe").unlink(missing_ok=True)
        failed |= subprocess.run(["clang", "--target=x86_64-pc-windows-msvc", "-Wall", "-Wextra", "-o", str(folder / f"{name}.exe"), str(ROOT / "scripts" / f"{name}.c"), *parts, *[f"-l{n}" for n in LIBS]]).returncode
    return failed


if sys.argv[1:2] == ["--build"]:
    sys.exit(build(Path(sys.argv[2])))
with tempfile.TemporaryDirectory(prefix="vein-probe-") as temp:
    failed = build(Path(temp))
    # The clipboard is checked in a process of its own, because it moves to another window station.
    for part in [["windows-probe.exe"], ["windows-probe.exe", "clipboard"], ["windows-probe-more.exe"], ["windows-probe-parts.exe", "quiet"]]:
        failed = failed or subprocess.run([str(Path(temp) / part[0]), *part[1:]], cwd=temp, timeout=60).returncode
    sys.exit(failed)
