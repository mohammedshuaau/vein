#!/usr/bin/env python3
"""Runs every Blood test in a few groups at the same time, and proves that none was left out.

  scripts/tests.py            all tests
  scripts/tests.py day core   only test files whose path contains one of these words

Blood runs one group on few cores, so four groups are faster than one. On a computer that is already busy they are not, so there are fewer then.
"""
import json
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BLOOD = next((str(p) for n in ("blood", "blood.exe") if (p := Path.home() / ".blood" / "bin" / n).exists()), "blood")
# No test may meet the keychain or the clipboard of whoever runs it. A computer without a keychain gives the same answers this way too.
APART = {**os.environ, "VEIN_KEYCHAIN": "memory", "VEIN_PASTEBOARD": "vein.test.blood"}
# These start other programs, so each group gets one of them.
HEAVY = ["src/app/media_tests.blood", "src/app/ext_install_tests.blood", "src/app/app_tests.blood"]


def free_hands() -> int:
    """How many groups this computer has room for now."""
    cores = os.cpu_count() or 2
    busy = os.getloadavg()[0] if hasattr(os, "getloadavg") else 0
    return max(1, min(4, int((cores - busy) / 2)))


def files() -> list[str]:
    return sorted(p.relative_to(ROOT).as_posix() for p in ROOT.rglob("*_tests.blood") if p.relative_to(ROOT).parts[0] not in (".blood", "build", "kits"))


def group(targets: list[str]) -> dict:
    told = once(targets)
    # A check or build that starts meanwhile, perhaps in another session, takes the compiler away. That says nothing about the tests.
    return once(targets) if "superseded" in json.dumps(told.get("refusals", "")) else told


def once(targets: list[str]) -> dict:
    said = subprocess.run([BLOOD, "test", "--json", *targets], cwd=ROOT, env=APART, capture_output=True, text=True, errors="replace")
    try:
        return json.loads(said.stdout)
    except ValueError:
        return {"ok": False, "choices": [], "error": (said.stdout + said.stderr)[-3000:]}


def run(only: list[str] | None = None) -> tuple[dict[str, bool], list[str]]:
    """Each test with whether it passed, and what went wrong."""
    chosen = [f for f in files() if not only or any(word in f for word in only)]
    # The heavy ones first, in different groups; the rest is dealt out by size.
    hands = free_hands()
    piles: list[list[str]] = [[] for _ in range(hands)]
    weight = [0] * hands
    for f in sorted(chosen, key=lambda f: (f not in HEAVY, -(ROOT / f).stat().st_size)):
        at = weight.index(min(weight))
        piles[at].append(f)
        weight[at] += (ROOT / f).stat().st_size * (6 if f in HEAVY else 1)
    results, trouble = {}, []
    with ThreadPoolExecutor(hands) as pool:
        for told in pool.map(group, [p for p in piles if p]):
            for c in told["choices"]:
                seen = c.get("observation") or {}
                good = seen.get("stop") == "Complete" and not c.get("refusal")
                results[c["name"].removeprefix("vein.")] = good
                if not good:
                    trouble.append(f"{c['name']}: {c.get('refusal') or seen.get('stop')} {seen.get('detail', '')}\n{seen.get('stderr', '')[-800:]}")
            if not told.get("ok"):
                trouble.append(told.get("error") or f"blood test: {told.get('failed')} failed, {told.get('refused')} refused: {json.dumps(told.get('refusals'))[:1500]}")
    if not only:
        listed = subprocess.run([BLOOD, "test", "--list", "--json"], cwd=ROOT, capture_output=True, text=True, errors="replace")
        try:
            missing = {c["name"].removeprefix("vein.") for c in json.loads(listed.stdout)["choices"]} - results.keys()
        except (ValueError, KeyError):
            missing = {"(the list of tests could not be read)"}
        trouble += [f"was not run: {name}" for name in sorted(missing)]
    return results, trouble


if __name__ == "__main__":
    done, wrong = run(sys.argv[1:])
    print(*wrong, sep="\n") if wrong else None
    print(f"{'FAIL' if wrong or not done else 'ok'} {sum(done.values())} of {len(done)} tests passed")
    sys.exit(1 if wrong or not done else 0)
