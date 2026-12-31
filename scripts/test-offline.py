#!/usr/bin/env python3
"""Checks that Vein talks to nobody by itself: it starts with an empty profile, is used, and must never reach out.

Vein goes online through `curl` and similar programs. So the connections of all its processes are read about five times a second, a program that
goes online must never be among them, and the app must not have tried something that a test holds back. A connection that lives for less than a
fifth of a second and has no program of its own could be missed. No account or sign-in may be on any page it visits.
"""
import ipaddress
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
APP = ROOT / "build" / ("vein.exe" if os.name == "nt" else "vein")
PLACES = ["2+2", "<esc>", "settings", "<esc>", "<open>", "tool:", "<say>", "<esc>", "ai:", "<say>", "<esc>", "mon:", "<wait>", "<esc>", "ext:", "<say>", "<esc>", "more:", "<say>", "<quit>"]
GOES_ONLINE = {"curl", "wget", "ssh", "sftp", "git", "nc", "openssl"}


def family(pid: int) -> dict[int, str]:
    """This process and everything it started, with the names of the programs."""
    if os.name == "nt":
        ask = "Get-CimInstance Win32_Process | ForEach-Object { \"$($_.ProcessId) $($_.ParentProcessId) $($_.Name)\" }"
        said = subprocess.run(["powershell", "-NoProfile", "-Command", ask], capture_output=True, text=True, errors="replace").stdout
    else:
        said = subprocess.run(["ps", "-axo", "pid=,ppid=,comm="], capture_output=True, text=True, errors="replace").stdout
    rows = [line.split(None, 2) for line in said.splitlines() if len(line.split(None, 2)) == 3]
    out, grew = {pid: "vein"}, True
    while grew:
        grew = False
        for own, parent, name in rows:
            if int(parent) in out and int(own) not in out:
                out[int(own)] = Path(name.strip()).name.lower().removesuffix(".exe")
                grew = True
    return out


def far_ends(pids: set[int]) -> list[str]:
    """The other ends of their connections that are not on this computer."""
    ends = []
    if os.name == "nt":
        rows = [line.split() for line in subprocess.run(["netstat", "-ano"], capture_output=True, text=True, errors="replace").stdout.splitlines()]
        ends = [r[2] for r in rows if len(r) == 5 and r[4].isdigit() and int(r[4]) in pids]
    elif sys.platform == "darwin":
        said = subprocess.run(["lsof", "-nP", "-a", "-i", "-p", ",".join(map(str, pids))], capture_output=True, text=True, errors="replace").stdout
        ends = [line.split("->")[1].split()[0] for line in said.splitlines() if "->" in line]
    else:
        said = subprocess.run(["ss", "-tunpH"], capture_output=True, text=True, errors="replace").stdout
        ends = [line.split()[5] for line in said.splitlines() if any(f"pid={p}," in line for p in pids) and len(line.split()) > 5]
    out = []
    for end in ends:
        host = end.rpartition(":")[0].strip("[]").split("%")[0]
        try:
            if not ipaddress.ip_address(host).is_loopback and not ipaddress.ip_address(host).is_unspecified:
                out.append(end)
        except ValueError:
            if host not in ("", "*", "localhost"):
                out.append(end)
    return out


assert not ipaddress.ip_address("2606:4700:4700::1111").is_loopback
home = Path(tempfile.mkdtemp(prefix="vein-walk.offline."))
try:
    own = os.environ | {"HOME": str(home), "USERPROFILE": str(home), "TMPDIR": str(home), "TEMP": str(home), "TMP": str(home), "VEIN_PASTEBOARD": "vein.test.offline", "VEIN_KEYCHAIN": "memory"}
    app = subprocess.Popen([str(APP), "--look", ",".join(PLACES)], cwd=ROOT, env=own, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True, errors="replace")
    looks, seen, began = 0, [], time.monotonic()
    while app.poll() is None and time.monotonic() - began < 60:
        now = family(app.pid)
        seen += far_ends(set(now)) + [f"started {name}" for name in now.values() if name in GOES_ONLINE]
        looks += 1
        time.sleep(0.2)
    if app.poll() is None:
        app.kill()
    said = app.communicate()[1]
    held = re.search(r"does not do this for real: (ask for exchange rates|open http\S*)", said)
    asks = re.search(r"\b(sign in|sign up|log in to|create an account|your account)\b", said, re.I)
    if seen or held or asks or app.returncode or looks < 5:
        print(*dict.fromkeys(seen), sep="\n")
        sys.exit(f"FAIL  exit {app.returncode}, {looks} looks, {len(seen)} signs of going online" + (f", tried to {held[1]}" if held else "") + (f", asks for an account: {asks[0]}" if asks else ""))
    print(f"ok    no connection left this computer in {looks} looks, and nothing asked for an account")
finally:
    shutil.rmtree(home, ignore_errors=True)
