#!/usr/bin/env python3
"""What Vein costs on this computer: time to the first window, memory, handles and hidden processor time, with a throwaway home.

  scripts/weight.py [OPENINGS]     50 openings unless told otherwise, about a minute

Nothing takes the keyboard, and only copies that this script starts are measured and stopped.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WINDOWS = os.name == "nt"
APP = ROOT / "build" / ("vein.exe" if WINDOWS else "vein")
REST = 10
# 500 openings take a few minutes.
PATIENCE = 1200


def weigh(pid: int) -> tuple[float, float, int]:
    """Megabytes, seconds of processor time, and open handles or files."""
    if WINDOWS:
        ask = f"$p = Get-Process -Id {pid}; \"$($p.PrivateMemorySize64) $($p.TotalProcessorTime.TotalSeconds) $($p.HandleCount)\""
        size, used, open_now = subprocess.run(["powershell", "-NoProfile", "-Command", ask], capture_output=True, text=True).stdout.split()
        return int(size) / 1048576, float(used.replace(",", ".")), int(open_now)
    if sys.platform == "darwin":
        told = subprocess.run(["footprint", str(pid)], capture_output=True, text=True).stdout
        size, unit = re.search(r"Footprint: ([\d.]+) (KB|MB|GB)", told).groups()
        clock = subprocess.run(["ps", "-o", "time=", "-p", str(pid)], capture_output=True, text=True).stdout.strip()
        used = sum(float(part) * 60**i for i, part in enumerate(reversed(clock.split(":"))))
        files = subprocess.run(["lsof", "-a", "-p", str(pid), "-d", "0-9999", "-Ff"], capture_output=True, text=True).stdout.count("\nf")
        return float(size) * {"KB": 1 / 1024, "MB": 1, "GB": 1024}[unit], used, files
    status = Path(f"/proc/{pid}/status").read_text()
    fields = Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()
    return int(re.search(r"VmRSS:\s+(\d+)", status)[1]) / 1024, (int(fields[11]) + int(fields[12])) / os.sysconf("SC_CLK_TCK"), len(os.listdir(f"/proc/{pid}/fd"))


def tell(what: str, pid: int) -> None:
    size, _, files = weigh(pid)
    before = weigh(pid)[1]
    time.sleep(REST)
    print(f"{what}: {size:.0f} MB, {files} handles, {weigh(pid)[1] - before:.2f} s of processor time in {REST} s", flush=True)


def rest(base: Path, env: dict[str, str]) -> bool:
    return play(base / "rest", env, "<esc>," + ",".join(["<wait>"] * 100), 15, "hidden, a moment after the start")


def use(base: Path, env: dict[str, str], openings: int) -> bool:
    script = "<esc>," + "<open>,<esc>," * openings + "<open>,<expect Apps>,<esc>," + ",".join(["<wait>"] * 100)
    return play(base / "use", env, script, 0, f"hidden, after {openings} openings")


def play(home: Path, env: dict[str, str], script: str, seconds: int, what: str) -> bool:
    """Plays the script in a home of its own and measures after so many seconds, or, with 0, after it saw its words."""
    home.mkdir()
    end = home / "look.log"
    with end.open("w") as log:
        it = subprocess.Popen([str(APP), "--look", script], env=env | {"HOME": str(home), "USERPROFILE": str(home)}, stderr=log, stdout=log)
    try:
        time.sleep(seconds)
        limit = time.monotonic() + PATIENCE
        while not seconds and "saw" not in end.read_text(errors="replace"):
            if time.monotonic() > limit:
                print(f"FAIL it did not get through in {PATIENCE} s:", what)
                return False
            if it.poll() is not None:
                print("FAIL it ended:", end.read_text(errors="replace")[-400:])
                return False
            time.sleep(1)
        time.sleep(4)
        tell(what, it.pid)
        return True
    finally:
        it.kill()
        it.wait()


def main(openings: int) -> int:
    base = Path(tempfile.mkdtemp(prefix="vein-walk."))
    env = os.environ | {"HOME": str(base), "USERPROFILE": str(base), "TMPDIR": str(base), "TEMP": str(base), "TMP": str(base),
                        "VEIN_PASTEBOARD": "vein.test.weight", "VEIN_KEYCHAIN": "memory"}
    try:
        firsts = []
        for _ in range(3):
            began = time.monotonic()
            one = subprocess.Popen([str(APP), "--look", "<expect Apps>,<quit>"], env=env, stderr=subprocess.PIPE, text=True)
            # One that hangs is ended, and then its words end too.
            late = threading.Timer(60, one.kill)
            late.start()
            for line in one.stderr:
                if line.startswith("saw"):
                    firsts.append(time.monotonic() - began)
                    break
            one.communicate()
            late.cancel()
        print("from start to words on the screen: " + ", ".join(f"{t:.2f}" for t in firsts) + " s", flush=True)
        # One copy rests and one is opened again and again, at the same time, so this takes about a minute.
        with ThreadPoolExecutor(2) as pool:
            jobs = [pool.submit(rest, base, env), pool.submit(use, base, env, openings)]
            return 0 if all(job.result() for job in jobs) else 1
    finally:
        shutil.rmtree(base, ignore_errors=True)


sys.exit(main(int(sys.argv[1]) if len(sys.argv) > 1 else 50))
