#!/usr/bin/env python3
"""Checks the clipboard on Linux with real programs on desktops of its own: X11, Sway, KDE and GNOME, those that are installed. They have no
screen, a folder of their own, and nothing to do with the clipboard of whoever runs this. Needs clang, xclip, wl-clipboard and Xvfb.
"""
import os
import shutil
import subprocess
import sys
import tempfile
import time
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PARTS = ["clipboard.c", "clipboard_put.c", "board.c", "board_x11.c", "board_wayland.c", "events.c", "keychain.c", "programs.c", "paste.c"]
bad = 0


def png(w: int, h: int, noise: bool = False) -> bytes:
    def chunk(name: bytes, data: bytes) -> bytes:
        return len(data).to_bytes(4, "big") + name + data + zlib.crc32(name + data).to_bytes(4, "big")
    rows = b"".join(b"\0" + (os.urandom(w * 3) if noise else bytes([30, 90, 200]) * w) for _ in range(h))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", w.to_bytes(4, "big") + h.to_bytes(4, "big") + b"\x08\x02\0\0\0") + chunk(b"IDAT", zlib.compress(rows, 1)) + chunk(b"IEND", b"")


class Desk:
    """One desktop, and the probe on it."""

    def __init__(self, name: str, room: Path, probe: Path):
        self.name, self.room, self.started, self.probe_at = name, room, [], probe
        self.env = {k: v for k, v in os.environ.items() if k not in ("WAYLAND_DISPLAY", "DISPLAY", "VEIN_PASTEBOARD", "VEIN_KEYCHAIN", "PULSE_SERVER")}
        self.env.update(XDG_RUNTIME_DIR=str(room / "run"), HOME=str(room), LIBGL_ALWAYS_SOFTWARE="1", WLR_BACKENDS="headless", WLR_RENDERER="pixman", WLR_LIBINPUT_NO_DEVICES="1", GSETTINGS_BACKEND="memory")
        (room / "run").mkdir(mode=0o700)
        self.probe: subprocess.Popen | None = None

    def start(self, *line: str) -> None:
        log = open(self.room / f"log-{len(self.started)}", "wb")
        self.started.append(subprocess.Popen(line, env=self.env, cwd=self.room, stdin=subprocess.DEVNULL, stdout=log, stderr=log))

    def wait_for(self, found) -> bool:
        for _ in range(100):
            if found():
                return True
            time.sleep(0.1)
        return False

    def open(self) -> bool:
        run = self.room / "run"
        sockets = lambda: [p for p in run.glob("wayland-*") if not p.name.endswith(".lock")]
        if self.name == "x11":
            number = 90 + os.getpid() % 400
            while Path(f"/tmp/.X11-unix/X{number}").exists():
                number += 1
            self.start("Xvfb", f":{number}", "-nolisten", "tcp")
            if not self.wait_for(Path(f"/tmp/.X11-unix/X{number}").exists):
                return False
            self.env["DISPLAY"] = f":{number}"
            if shutil.which("openbox"):
                self.start("openbox")
                time.sleep(0.5)
        else:
            if self.name == "sway":
                (self.room / "config").write_text("output HEADLESS-1 resolution 1280x800\nxwayland disable\n")
                self.start("dbus-run-session", "--", "sway", "-c", str(self.room / "config"))
            elif self.name == "kde":
                self.start("dbus-run-session", "--", "kwin_wayland", "--virtual", "--socket", "wayland-vein")
            elif self.name == "gnome":
                # Tells the display of its Xwayland and the key to it, as a real session does. It only starts when a program wants it.
                self.start("dbus-run-session", "--", "mutter", "--wayland", "--headless", "--virtual-monitor", "1280x800", "--", "sh", "-c", "echo $DISPLAY $XAUTHORITY > display; exec sleep 600")
            if not self.wait_for(sockets):
                return False
            self.env["WAYLAND_DISPLAY"] = sockets()[0].name
            if self.name == "gnome":
                told = self.room / "display"
                if not self.wait_for(lambda: told.exists() and told.read_text().strip()):
                    return False
                self.env["DISPLAY"], self.env["XAUTHORITY"] = told.read_text().split()
            time.sleep(0.5)
        self.probe = subprocess.Popen([str(self.probe_at)], env=self.env, cwd=self.room, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        return True

    def ask(self, line: str) -> str:
        self.probe.stdin.write(line + "\n")
        self.probe.stdin.flush()
        return self.probe.stdout.readline().strip()

    def other(self, *line: str, give: bytes | None = None) -> bytes:
        """Another program. Those that copy stay behind to give it away, so only its first part is waited for."""
        with open(self.room / "other", "wb") as out:
            subprocess.run(line, env=self.env, cwd=self.room, input=give, stdout=out, stderr=subprocess.DEVNULL, timeout=20)
        return (self.room / "other").read_bytes()

    def copy(self, data: bytes, kind: str = "") -> None:
        if self.name in ("sway", "kde"):
            self.other("wl-copy", *(["--type", kind] if kind else []), give=data)
        else:
            self.other("xclip", "-selection", "clipboard", "-i", *(["-t", kind] if kind else []), give=data)

    def paste(self, kind: str = "") -> bytes:
        if self.name in ("sway", "kde"):
            return self.other("wl-paste", "--no-newline", *(["--type", kind] if kind else []))
        return self.other("xclip", "-selection", "clipboard", "-o", *(["-t", kind] if kind else []))

    def close(self) -> None:
        for p in [self.probe, *reversed(self.started)]:
            if p and p.poll() is None:
                p.terminate()
                try:
                    p.wait(5)
                except subprocess.TimeoutExpired:
                    p.kill()


def check(desk: Desk, what: str, ok: bool, seen: object = "") -> None:
    global bad
    print(f"{'ok  ' if ok else 'FAIL'} {desk.name}: {what}" + ("" if ok else f"  [{str(seen)[:300]}]"), flush=True)
    bad += not ok


def told_only(said: str) -> bool:
    """A marked copy is told, and nothing of it."""
    return said.startswith("kind 4") and said.endswith("(0)") and "secret" not in said and "hunter2" not in said


def walk(d: Desk) -> None:
    says = d.ask("access")
    check(d, "the clipboard can be seen", says == "access 2", says)
    d.copy(b"before it was on")
    d.ask("watch 1")
    says = d.ask("take 700")
    check(d, "what was there before is not taken", says.startswith("kind 0"), says)
    d.copy("Þis is 你好 🙂".encode())
    says = d.ask("take 4000")
    check(d, "text with letters of every kind", says.startswith("kind 1") and "text Þis is 你好 🙂 (19)" in says, says)
    d.copy(b"x" * 400_000)
    says = d.ask("take 4000")
    check(d, "a long text", says.startswith("kind 1") and says.endswith("(400000)"), says)
    d.copy(b"x" * 600_000)
    says = d.ask("take 700")
    check(d, "of a text that is too long only that it is there", told_only(says), says)
    d.copy(b"# a list\r\nfile:///tmp/a%20b%C3%A9.txt\r\nhttps://example.com/x\r\nfile://localhost/etc/hosts\r\nfile:///bad%0Aname\r\nfile:///bad%zz\r\nfile:///no%FFtext\r\nfile://other/share\r\n", "text/uri-list")
    says = d.ask("take 4000")
    check(d, "files, without what is no file here", says.startswith("kind 2") and "text /tmp/a bé.txt|/etc/hosts (" in says, says)
    check(d, "copied files are read when asked", d.ask("copied").startswith("copied /tmp/a bé.txt|/etc/hosts ("))
    small, large = png(40, 30), png(2400, 1600, True)
    d.copy(small, "image/png")
    says = d.ask("take 4000")
    check(d, "a picture", "picture 40 x 30" in says and (d.room / "took-0.png").read_bytes() == small, says)
    d.copy(large, "image/png")
    says = d.ask("take 6000")
    check(d, f"a picture of {len(large) // 1_000_000} MB", "picture 2400 x 1600" in says and (d.room / "took-1.png").read_bytes() == large, says)
    check(d, "only the user can read it", (d.room / "took-1.png").stat().st_mode & 0o777 == 0o600)
    d.copy(b"not a picture at all, although it says so", "image/png")
    check(d, "something else under the name of a picture is refused", told_only(d.ask("take 700")))
    d.copy(b"secret", "x-kde-passwordManagerHint")
    check(d, "of a marked copy only that it is there", told_only(d.ask("take 700")))

    check(d, "Vein copies", d.ask("copy Orchid é") == "copy 1")
    check(d, "and another program pastes it", d.paste() == "Orchid é".encode(), d.paste())
    check(d, "its own copy does not come back", d.ask("take 700").startswith("kind 0"))
    check(d, "it can read its own copy", d.ask("secret") == "secret Orchid é (9)")
    (d.room / "one two.txt").write_text("1")
    (d.room / "é.txt").write_text("2")
    says = d.ask(f"files {d.room}/one two.txt|{d.room}/é.txt|/not/there")
    got = d.paste("text/uri-list")
    check(d, "files are given as addresses", says == "files 1" and got == f"file://{d.room}/one%20two.txt\r\nfile://{d.room}/%C3%A9.txt\r\n".encode(), got)
    check(d, "and for the file manager of GNOME", d.paste("x-special/gnome-copied-files").startswith(b"copy\nfile://"))
    check(d, "no files, no copy", d.ask("files /not/there") == "files 0")
    says = d.ask("image took-1.png")
    got = d.paste("image/png")
    check(d, "a large picture is given back whole", says == "image 1" and got == large, (says, len(got)))
    (d.room / "words.png").write_text("only words in here")
    check(d, "what is no picture is not offered as one", d.ask("image words.png") == "image 0")

    d.copy(b"key-123\n")
    d.ask("take 1000")
    check(d, "a key is read without its line end", d.ask("secret") == "secret key-123 (7)")
    for i in range(20):
        d.copy(f"fast {i}".encode())
    time.sleep(0.3)
    says = d.ask("take 1000")
    check(d, "after many copies at once the last one is there", "text fast 19 (" in says, says)
    before = int(d.ask("used").split()[1])
    time.sleep(3)
    used = int(d.ask("used").split()[1]) - before
    check(d, f"it sleeps while nothing happens ({used} us in 3 s)", used < 2000)
    d.ask("watch 0")
    d.copy(b"after it was off")
    check(d, "nothing is taken once it is off", d.ask("take 700").startswith("kind 0"))
    d.ask("watch 1")
    d.copy(b"on again")
    says = d.ask("take 4000")
    check(d, "and it can be turned on again", "text on again (" in says, says)
    # A program that asks for a large picture and then does not read it, while another one pastes.
    d.ask("image took-1.png")
    stuck = subprocess.Popen(["xclip", "-selection", "clipboard", "-o", "-t", "image/png"] if d.name in ("x11", "gnome") else ["wl-paste", "-t", "image/png"], env=d.env, stdout=subprocess.PIPE)
    d.started.append(stuck)
    time.sleep(0.5)
    began = time.time()
    got = d.paste("image/png")
    took = time.time() - began
    check(d, f"a program that does not read holds up nobody else ({took * 1000:.0f} ms)", got == large and took < 1, len(got))
    began = time.time()
    says = d.ask("copy after the slow one")
    check(d, "nor Vein's next copy", says == "copy 1" and time.time() - began < 1 and d.paste() == b"after the slow one", says)
    stuck.kill()
    if d.name == "x11":
        def deaf() -> subprocess.Popen:
            p = subprocess.Popen([str(d.probe_at), "deaf"], env=d.env)
            d.started.append(p)
            time.sleep(0.3)
            return p
        first = deaf()
        began = time.time()
        says = d.ask("copy while it hangs")
        took = time.time() - began
        check(d, f"Vein copies at once although another program never answers ({took * 1000:.0f} ms)", says == "copy 1" and took < 0.3 and d.paste() == b"while it hangs", says)
        first.kill()
        second = deaf()
        began = time.time()
        d.copy(b"after the one that hangs")
        says = d.ask("take 4000")
        check(d, "and the next copy is kept at once", "text after the one that hangs (" in says and time.time() - began < 1, says)
        third = deaf()
        d.copy(b"hunter2", "x-kde-passwordManagerHint")
        check(d, "but not a password", told_only(d.ask("take 700")))
        fourth = deaf()
        began = time.time()
        says = d.ask("secret")
        check(d, "asking a program that hangs has an end", says == "secret  (0)" and time.time() - began < 8, says)
        for p in (second, third, fourth):
            p.kill()
    if d.name == "x11" and shutil.which("zenity") and shutil.which("xdotool"):
        # A real program with a field, which prints what is in it when Return is pressed. The long way back takes the most key presses that a snippet needs.
        for text, back in (("pasted é", 2), ("a" * 50 + "b" * 400, 400)):
            out = open(d.room / "typed", "wb")
            field = subprocess.Popen(["zenity", "--entry"], env={**d.env, "GDK_BACKEND": "x11"}, stdout=out, stderr=subprocess.DEVNULL)
            time.sleep(2)
            d.ask(f"copy {text}")
            d.ask(f"paste {back}")
            time.sleep(1 + back / 100)
            d.other("xdotool", "type", "X")
            d.other("xdotool", "key", "Return")
            field.wait(10)
            got = (d.room / "typed").read_text().strip()
            check(d, f"pasting into another program, with the cursor moved back {back} letters", got == f"{text[:-back]}X{text[-back:]}", got)
    print(f"     {d.name}: {d.ask('used')}")


def main() -> int:
    wanted = sys.argv[1:] or ["x11", "sway", "kde", "gnome"]
    needs = {"x11": "Xvfb", "sway": "sway", "kde": "kwin_wayland", "gnome": "mutter"}
    with tempfile.TemporaryDirectory(prefix="vein-clip-") as temp:
        probe = Path(temp) / "probe"
        guard = ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"] if os.environ.get("GUARD") else ["-O2"]
        made = subprocess.run([os.environ.get("CC", "clang"), "-std=gnu11", "-Wall", "-Wextra", "-Werror", *guard, "-I", str(ROOT / "src/platform/linux"), "-o", str(probe), str(ROOT / "scripts/clipboard-probe.c"),
                               *(str(ROOT / "src/platform/linux" / p) for p in PARTS), "-lpthread", "-lwayland-client", "-lxcb"])
        if made.returncode:
            return 1
        ran = 0
        for name in wanted:
            if not shutil.which(needs[name]):
                print(f"--   {name}: {needs[name]} is not installed")
                continue
            ran += 1
            room = Path(temp) / name
            room.mkdir()
            desk = Desk(name, room, probe)
            try:
                if desk.open():
                    walk(desk)
                else:
                    check(desk, "the desktop starts", False, "".join(p.read_text(errors="replace")[-600:] for p in room.glob("log-*")))
            except (OSError, ValueError, IndexError, subprocess.TimeoutExpired) as why:
                check(desk, "it goes through to the end", False, repr(why))
            finally:
                desk.close()
    if not ran:
        # Nothing was checked, which QA counts as not run.
        return 3
    print("Clipboard passed" if not bad else f"{bad} failed")
    return bool(bad)


sys.exit(main())
