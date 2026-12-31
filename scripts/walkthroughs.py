#!/usr/bin/env python3
"""Runs the walkthroughs of the built app, on Mac, Windows and Linux.

Each has its own home, clipboard and keychain, and none takes the keyboard. Two of them wait a fixed moment for real programs, so they run
alone. The others run three at a time on the Mac and one after the other elsewhere. With names, runs only those: scripts/walkthroughs.py selftest-ext selftest-ai
With --all-lines it prints every check.
"""
import os
import shutil
import signal
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WINDOWS = os.name == "nt"
APP = ROOT / "build" / ("vein.exe" if WINDOWS else "vein")
ALL = ["ext", "dev", "", "skins", "find", "ai", "tools", "polish", "reviews", "spaces", "monitor", "media", "shots", "apps", "remote", "sync", "shelf", "pictures"]
ALONE = {"selftest-ext", "selftest-dev"}
# A walkthrough that hangs is stopped after this many seconds.
PATIENCE = 90


def walk(name: str, base: Path, extra: dict[str, str], every_line: bool = False) -> bool:
    home, temp = base / f"home-{name}", base / f"tmp-{name}"
    home.mkdir()
    temp.mkdir()
    own = {"HOME": str(home), "USERPROFILE": str(home), "TMPDIR": str(temp), "TEMP": str(temp), "TMP": str(temp),
           "VEIN_PASTEBOARD": f"vein.test.{name}", "VEIN_KEYCHAIN": "memory"}
    log = base / f"{name}.log"
    with log.open("wb") as out:
        try:
            code = subprocess.run([str(APP), f"--{name}"], cwd=ROOT, env=os.environ | own | extra, stdout=out, stderr=subprocess.STDOUT, timeout=PATIENCE).returncode
        except subprocess.TimeoutExpired:
            code = f"stopped after {PATIENCE} s"
    lines = log.read_text(errors="replace").splitlines()
    if every_line:
        print(*lines, sep="\n", flush=True)
    if code == 0:
        print(f"ok    {name} ({sum(l.startswith('ok') for l in lines)} checks)", flush=True)
        return True
    print(f"FAIL  {name} (exit {code})", *lines[-3:], sep="\n", flush=True)
    return False


def main(names: list[str]) -> int:
    every_line = "--all-lines" in names
    names = [n for n in names if n != "--all-lines"]
    names = names or ["selftest" + (f"-{n}" if n else "") for n in ALL]
    base = Path(tempfile.mkdtemp(prefix="vein-walk."))
    extra: dict[str, str] = {}
    server = None
    provider = subprocess.Popen([sys.executable, str(ROOT / "scripts" / "mock-ai.py")], stdout=subprocess.PIPE, text=True)
    dav = subprocess.Popen([sys.executable, str(ROOT / "scripts" / "mock-dav.py")], stdout=subprocess.PIPE, text=True)
    service = subprocess.Popen([sys.executable, str(ROOT / "scripts" / "mock-sign-in.py")], stdout=subprocess.PIPE, text=True)
    try:
        extra["VEIN_TEST_SERVICE"] = service.stdout.readline().strip()
        extra["VEIN_TEST_DAV"] = dav.stdout.readline().strip()
        extra["VEIN_AI_MOCK_URL"] = provider.stdout.readline().strip()
        if "selftest-remote" in names:
            # A server of our own on this computer. Windows has none for ordinary users.
            if WINDOWS or not shutil.which("sshd", path=os.environ.get("PATH", "") + ":/usr/sbin"):
                print("--    selftest-remote (not run: there is no sshd to start here)", flush=True)
                names = [n for n in names if n != "selftest-remote"]
            else:
                subprocess.run([str(ROOT / "scripts" / "ssh-fixture.sh"), str(base / "ssh")], check=True)
                server = int((base / "ssh" / "pid").read_text())
                extra["VEIN_TEST_SSH"] = str(base / "ssh")
        good = [walk(n, base, extra, every_line) for n in names if n in ALONE]
        # Windows and Linux give a system-wide shortcut to one program only, so there they take turns.
        with ThreadPoolExecutor(3 if sys.platform == "darwin" else 1) as pool:
            good += pool.map(lambda n: walk(n, base, extra, every_line), [n for n in names if n not in ALONE])
        return 0 if all(good) else 1
    finally:
        for one in (provider, dav, service):
            one.kill()
            one.wait()
        if server:
            os.kill(server, signal.SIGTERM)
        shutil.rmtree(base, ignore_errors=True)


sys.exit(main(sys.argv[1:]))
