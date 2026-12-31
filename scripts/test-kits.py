#!/usr/bin/env python3
"""Runs the tests of the extension kits and of the example extension, side by side. A kit whose language is not installed is left out by name.

With names, such as `test-kits.py swift`, only those, and the answer is 3 when one of them cannot run here.
"""
import os
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BLOOD = next((str(p) for n in ("blood", "blood.exe") if (p := Path.home() / ".blood" / "bin" / n).exists()), "blood")


def kits(tmp: str) -> list[tuple[str, str, list[list[str]], Path]]:
    """Name, the program it needs, its commands and where they run."""
    unit = [sys.executable, "-W", "error", "-m", "unittest", "discover", "-s"]
    swift, rust = str(Path(tmp) / "swift-kit"), str(Path(tmp) / "rust-kit")
    return [
        ("python", sys.executable, [[*unit, "kits/python"]], ROOT),
        ("api-playground", sys.executable, [[*unit, "examples/extensions/api-playground"]], ROOT),
        ("typescript", "node", [["node", "--test", "kits/typescript/vein_ext.test.ts"]], ROOT),
        ("text-tools", "node", [["node", "--test", "examples/extensions/text-tools/main.test.ts"]], ROOT),
        ("shell", "sh", [["sh", "kits/shell/test_vein_ext.sh"]], ROOT),
        ("swift", "swiftc", [["swiftc", "-parse-as-library", "kits/swift/VeinExt.swift", "kits/swift/test_vein_ext.swift", "-o", swift], [swift]], ROOT),
        ("rust", "rustc", [["rustc", "--edition", "2021", "-D", "warnings", "--test", "kits/rust/vein_ext.rs", "-o", rust], [rust]], ROOT),
        ("blood", BLOOD, [[BLOOD, "test"]], ROOT / "kits" / "blood"),
    ]


MISSING = 3


def check(kit: tuple[str, str, list[list[str]], Path]) -> bool | None:
    name, needs, commands, where = kit
    if not shutil.which(needs):
        print(f"--    {name} (not run: {needs} is not installed)", flush=True)
        return None
    for command in commands:
        done = subprocess.run(command, cwd=where, capture_output=True, text=True, errors="replace", env=os.environ | {"PYTHONDONTWRITEBYTECODE": "1"})
        if done.returncode:
            print(f"FAIL  {name}\n{(done.stdout + done.stderr)[-1500:]}", flush=True)
            return False
    print(f"ok    {name}", flush=True)
    return True


with tempfile.TemporaryDirectory(prefix="vein-walk.kits.") as folder, ThreadPoolExecutor(3) as pool:
    # The Blood kit builds in a folder of its own, which is not kept.
    made = ROOT / "kits" / "blood" / ".blood"
    before = made.exists()
    chosen = [k for k in kits(folder) if not sys.argv[1:] or k[0] in sys.argv[1:]]
    good = list(pool.map(check, chosen))
    if not before:
        shutil.rmtree(made, ignore_errors=True)
if not good or False in good:
    sys.exit(1)
sys.exit(MISSING if sys.argv[1:] and None in good else 0)
