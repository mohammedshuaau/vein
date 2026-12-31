#!/usr/bin/env python3
"""Presses, clicks and types at random in the real windows of throwaway copies of Vein, and tells when one ends by itself.

  scripts/random-play.py            four minutes of it, on this computer about one minute
  scripts/random-play.py 60 200     sixty minutes, beginning with seed 200
  scripts/random-play.py 1 217      seed 217 once more

The same number always plays the same. Nothing outside Vein is opened or changed (`vein --look`), each copy has a home, a clipboard and a keychain of its
own, and on the Mac the system keeps it off the network. The keyboard is not taken, but windows float on the screen."""
import os
import random
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
VEIN = ROOT / "build" / ("vein.exe" if os.name == "nt" else "vein")
PARTS = 120  # Half a second each.
OFFLINE = ["/usr/bin/sandbox-exec", "-p", "(version 1)(allow default)(deny network*)"] if sys.platform == "darwin" else []
WORDS = ["ext:", "script:", "tool:", "app:", "file:", "clip:", "link:", "snip:", "win:", "dev:", "skin:", "calc:", "sys:", "ai:", "emoji:", "auto:", "more:", "a", "sa", "json", "note", "2+2", "12 kg in lb",
         "#ff8800", "days since 1 jan", "tea in 20 minutes", "12.50 lunch", "new", "delete", "é日🇲🇻", "~/", "/", "*.pdf", "regex:a+", "time in tokyo", "import", "export", "settings", "password", "qr", "focus"]
KEYS = [13] * 6 + [27] * 5 + [9] * 3 + [127] * 3 + [63232] * 4 + [63233] * 8 + [63234, 63235] * 2 + ["k 1"] * 5 + ["y 1", "f 3", "c 1", "c 5", "n 1", "w 1", "e 1", "48 1", "63276", "63277", "63273", "63275"]


def script(seed: int) -> str:
    dice = random.Random(seed)
    parts = []
    for _ in range(PARTS):
        n = dice.random()
        if n < 0.30:
            parts.append(f"<type {dice.choice(WORDS)}>")
        elif n < 0.78:
            parts.append(f"<key {dice.choice(KEYS)}>")
        elif n < 0.93:
            parts.append(f"<click {dice.randrange(0, 700)} {dice.randrange(0, 500)}>")
        elif n < 0.96:
            parts.append(f"<drag {dice.randrange(0, 700)} {dice.randrange(0, 500)} {dice.randrange(0, 700)} {dice.randrange(0, 500)}>")
        else:
            parts.append(f"<wheel {dice.randrange(0, 700)} {dice.randrange(0, 500)} {dice.randrange(-900, 900)}>")
        # Something may have closed it.
        if dice.random() < 0.1:
            parts.append("<open>")
    return ",".join([*parts, "<open>", "<quit>"])


HOMES = tempfile.mkdtemp(prefix="vein-plays.")


def play(seed: int) -> str:
    home = tempfile.mkdtemp(prefix="vein-play.", dir=HOMES)
    env = {**os.environ, "HOME": home, "USERPROFILE": home, "VEIN_PASTEBOARD": f"vein.test.play{seed}", "VEIN_KEYCHAIN": "memory"}
    try:
        done = subprocess.run([*OFFLINE, str(VEIN), "--look", script(seed)], env=env, capture_output=True, text=True, errors="replace", timeout=PARTS + 60)
        why = "" if done.returncode == 0 else f"ended with {done.returncode}: {done.stderr[-1500:]}"
    except subprocess.TimeoutExpired:
        why = "did not come to its end"
    finally:
        shutil.rmtree(home, ignore_errors=True)
    print(f"{'FAIL' if why else 'ok  '} seed {seed} {why}", flush=True)
    return why


def main() -> int:
    minutes, first = (int(a) for a in [*sys.argv[1:], "4", "1"][:2]) if len(sys.argv) != 2 else (int(sys.argv[1]), 1)
    with ThreadPoolExecutor(4) as pool:
        bad = [w for w in pool.map(play, range(first, first + minutes)) if w]
    # The system can write into a home a moment after its app ended, so all of them go once more at the end.
    shutil.rmtree(HOMES, ignore_errors=True)
    print(f"{minutes} minutes played, {len(bad)} ended by themselves")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
