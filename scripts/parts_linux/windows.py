"""Passwords, and the blur behind the panel. Part of scripts/test-parts-linux.py."""
import os
import shutil
import subprocess
import time
from pathlib import Path

from desk import Probe, base_env, check, home


def passwords() -> None:
    tools, noted = home / "secrets", home / "noted"
    tools.mkdir()
    for name in ("cat", "sleep", "sh"):
        (tools / name).symlink_to(shutil.which(name))

    def tool(name: str, body: str) -> None:
        (tools / name).write_text(f"#!/bin/sh\n{body}\n")
        (tools / name).chmod(0o755)

    def pin(answer: str) -> str:
        return f"echo OK ready\nwhile read -r line; do echo \"$line\" >> {noted}\ncase $line in GETPIN) {answer};; *) echo OK;; esac; done"

    env = {"PATH": str(tools), "DISPLAY": ":nowhere", "XDG_CURRENT_DESKTOP": "GNOME"}
    v = Probe(**env)
    check("secret: without a program it is not possible", v.ask("secret", "Vein", "Words") == "none")
    tool("zenity", f"printf '%s\\n' \"$@\" >> {noted}\necho 'from  zenity '")
    check("secret: zenity", v.ask("secret", "Vein", "A \\n b") == "13 from  zenity " and "--hide-text\n--title=Vein\n--text=A \\\\n b" in noted.read_text(), noted.read_text())
    tool("zenity", "exit 1")
    check("secret: Cancel in zenity is not the same as an empty password", v.ask("secret", "Vein", "Words") == "no answer")
    noted.unlink()
    tool("pinentry-gnome3", pin("echo 'S A NOTE'; echo 'D a%25b%0Ac d'; echo 'D é'; echo OK"))
    said = v.ask("secret", "Ve\x01in", "100% sure?")
    check("secret: pinentry comes first, with odd signs", said == "9 a%b|c dé", repr(said))
    check("secret: and is told what to show", noted.read_text().split("\n")[:3] == ["SETTITLE Ve in", "SETDESC 100%25 sure?", "SETPROMPT Password:"], noted.read_text())
    tool("pinentry-gnome3", pin("echo 'ERR 83886179 Operation cancelled <Pinentry>'"))
    check("secret: Cancel in pinentry is not the same as an empty password", v.ask("secret", "Vein", "Words") == "no answer")
    tool("zenity", "echo second")
    tool("pinentry-gnome3", pin("echo 'ERR 83918950 Inappropriate ioctl for device <Pinentry>'"))
    check("secret: a pinentry without a window is passed over", v.ask("secret", "Vein", "Words") == "6 second")
    tool("pinentry-gnome3", pin(f"echo 'D {'x' * 700}'; echo 'D {'y' * 9000}'; echo OK"))
    check("secret: one that is too long is told and not given", v.ask("secret", "Vein", "Words") == "9700 ")
    tool("kdialog", f"echo \"$*\" > {noted}; echo kde")
    (tools / "pinentry-gnome3").unlink()
    v.end()
    v = Probe(**env | {"XDG_CURRENT_DESKTOP": "KDE"})
    check("secret: kdialog on KDE", v.ask("secret", "Vein", "--help") == "3 kde" and noted.read_text() == "--title=Vein --password  --help\n", noted.read_text())
    check("secret: words of any length", v.ask("secret", "é" * 3000, "%" * 5000) == "3 kde")
    v.end()
    v = Probe(**env | {"DISPLAY": ""})
    check("secret: without a display it is not possible", v.ask("secret", "Vein", "Words") == "none")
    v.end()
    # Vein quits, or is ended, while the window is open.
    tool("zenity", f"echo $$ > {noted}; exec sleep 600")
    (tools / "kdialog").unlink()
    noted.unlink()
    v = Probe(**env)
    v.run.stdin.write("secret\ta\tb\n")
    v.run.stdin.flush()
    while not noted.exists() or not noted.read_text():
        time.sleep(0.05)
    v.run.kill()
    v.run.wait()
    time.sleep(0.2)
    check("secret: the window goes with Vein", not Path(f"/proc/{noted.read_text().strip()}").exists())
    v = Probe(**env)
    v.ask("quit")
    check("secret: nothing is asked while Vein quits", v.ask("secret", "a", "b") == "no answer" and v.took < 100)
    v.end()


def the_blur() -> None:
    number = 100 + os.getpid() % 400
    while Path(f"/tmp/.X11-unix/X{number}").exists():
        number += 1
    screen = subprocess.Popen(["Xvfb", f":{number}", "-nolisten", "tcp", "-noreset"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    env = os.environ | {"DISPLAY": f":{number}"}
    for _ in range(100):
        if subprocess.run(["xprop", "-root"], env=env, capture_output=True).returncode == 0:
            break
        time.sleep(0.05)
    v = Probe(DISPLAY=f":{number}")
    name = "_KDE_NET_WM_BLUR_BEHIND_REGION"
    root = lambda *a: subprocess.run(["xprop", "-root", *a], env=env, check=True)
    region = lambda w: subprocess.run(["xprop", "-id", w, "-notype", name], env=env, capture_output=True, text=True).stdout.strip()
    check("blur: without a window there is none", v.ask("glass", 1, 80, 10) == "0")
    v.ask("window", 1, "Vein Settings")
    other = v.ask("window", 0, "Vein")
    check("blur: a desktop that makes none", v.ask("glass", 1, 80, 10) == "0" and "not found" in region(other), region(other))
    root("-f", name, "32c", "-set", name, "0")
    check("blur: a window that is solid", v.ask("glass", 1, 80, 10) == "0")
    v.end()
    v = Probe(DISPLAY=f":{number}")
    settings, panel = v.ask("window", 1, "Vein Settings"), v.ask("window", 1, "Vein")
    check("blur: the panel gets it", v.ask("glass", 1, 80, 0) == "1" and region(panel).endswith("= 0, 0, 200, 80"), region(panel))
    check("blur: and no other window", "not found" in region(settings))
    v.ask("glass", 1, 80, 12)
    numbers = [int(n) for n in region(panel).split("=")[1].split(",")]
    rows = [numbers[i : i + 4] for i in range(0, len(numbers), 4)]
    whole = sum(r[2] * r[3] for r in rows)
    check(f"blur: round corners are {len(rows)} rectangles without gaps, none outside", all(a[1] + a[3] == b[1] for a, b in zip(rows, rows[1:])) and rows[-1][1] + rows[-1][3] == 80
          and all(r[0] * 2 + r[2] == 200 for r in rows) and 0 <= 200 * 80 - whole - 0.8584 * 144 < 30 and rows == [[r[0], 80 - r[1] - r[3], r[2], r[3]] for r in reversed(rows)], rows)
    check("blur: sizes that make no sense", [v.ask("glass", 1, *s) for s in [(1e9, 1e9), ("nan", 5), (-5, 5), (1, 900)]] == ["1", "0", "0", "1"])
    v.ask("glass", 1, 80, 12)
    check("blur: a skin without glass takes it away", v.ask("glass", 0, 80, 12) == "0" and "not found" in region(panel))
    root("-remove", name)
    check("blur: a desktop that stops making it", v.ask("glass", 1, 80, 12) == "0")
    v.end()
    v = Probe(DISPLAY=f":{number}", WAYLAND_DISPLAY="wayland-9")
    check("blur: none under Wayland", v.ask("glass", 1, 80, 12) == "0")
    v.end()
    screen.kill()
    screen.wait()
