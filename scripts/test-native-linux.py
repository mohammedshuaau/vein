#!/usr/bin/env python3
"""Checks the native code for Linux that needs no window: helper programs that hang, open at login, the second start, the keychain, and speaking
through Orca. Needs clang, python3-gi and dbus. The home and the message bus are its own, so nothing of the user is touched, and nothing is said aloud.

The keychain is checked when gnome-keyring is there. KEYRING can name its program.
"""
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PARTS = ["programs", "events", "menu", "login", "keychain", "bus", "speech"]
WORDS = ["Orchid, button", 'Quotes " and \\ and \'', "你好 🍊", "x" * 6000]

if "DBUS_SESSION_BUS_ADDRESS" not in os.environ or os.environ.get("VEIN_OWN_BUS") != "1":
    sys.exit(subprocess.run(["dbus-run-session", "--", sys.executable, __file__, *sys.argv[1:]], env={**os.environ, "VEIN_OWN_BUS": "1"}).returncode)

import gi  # noqa: E402

gi.require_version("Gio", "2.0")
from gi.repository import Gio, GLib  # noqa: E402

try:
    from gi.repository import GioUnix
    Entry = GioUnix.DesktopAppInfo
except ImportError:
    Entry = Gio.DesktopAppInfo

bad = 0
missing = False


def check(what: str, ok: bool, more: str = "") -> None:
    global bad
    bad |= not ok
    print("ok  " if ok else "FAIL", what, "" if ok else more, flush=True)


def orca(name: str, slow: bool = False) -> tuple[subprocess.Popen, Path]:
    """A stand-in for Orca in a process of its own, which writes down what it was asked to say."""
    heard = Path(tempfile.mkstemp(dir=home)[1])
    code = f"""
import time, sys
from gi.repository import Gio, GLib
name = {name!r}
node = Gio.DBusNodeInfo.new_for_xml('<node><interface name="%s"><method name="PresentMessage"><arg type="s" direction="in"/><arg type="b" direction="out"/></method></interface></node>' % name)
def called(bus, sender, path, face, method, args, call):
    if {slow}: time.sleep(20)
    with open({str(heard)!r}, "a") as f: f.write(args.unpack()[0] + "\\n")
    call.return_value(GLib.Variant("(b)", (True,)))
def ready(bus, name): bus.register_object("/" + name.replace(".", "/"), node.interfaces[0], called, None, None)
Gio.bus_own_name(Gio.BusType.SESSION, name, 0, ready, lambda *a: (print("up", flush=True)), None)
GLib.MainLoop().run()
"""
    program = subprocess.Popen([sys.executable, "-c", code], stdout=subprocess.PIPE, text=True)
    program.stdout.readline()
    return program, heard


with tempfile.TemporaryDirectory(prefix="vein-native-") as temp:
    home = Path(temp)
    # Signs with a meaning in desktop files, all in the name of the folder. Not `%`, which GLib itself does not find again.
    odd = home / 'a "b" $c \\e'
    odd.mkdir()
    probe = odd / "probe"
    built = subprocess.run(["clang", "-std=gnu11", "-g", "-fsanitize=address,undefined", "-Wall", "-Wextra", "-Werror", "-o", str(probe), str(ROOT / "scripts/linux-probe.c"),
                            *[str(ROOT / f"src/platform/linux/{p}.c") for p in PARTS], "-lpthread"])
    if built.returncode:
        sys.exit(1)
    run = home / "run"
    run.mkdir(mode=0o700)
    env = {k: v for k, v in os.environ.items() if not k.startswith("VEIN_")} | {"HOME": temp, "XDG_CONFIG_HOME": f"{temp}/new/config", "XDG_RUNTIME_DIR": str(run), "XDG_DATA_HOME": f"{temp}/data"}

    def ask(*words: str, **more: str) -> tuple[int, str]:
        done = subprocess.run([str(probe), *words], env=env | more, capture_output=True, text=True, timeout=50)
        return done.returncode, done.stdout + done.stderr

    for part in ["programs", "second", "files"]:
        code, said = ask(part)
        print(said, end="")
        bad |= code != 0

    entry = home / "new/config/autostart/vein.desktop"
    check("open at login makes its folders", ask("login", "1")[1] == "1\n" and entry.exists() and entry.stat().st_mode & 0o77 == 0)
    file = GLib.KeyFile()
    file.load_from_file(str(entry), 0)
    parts = GLib.shell_parse_argv(file.get_string("Desktop Entry", "Exec"))[1]
    check("the system reads the program's path back as it is", parts == [str(probe)], repr(parts))
    check("the entry is a valid one", Entry.new_from_filename(str(entry)).get_commandline() != "")
    entry.write_text(entry.read_text().replace("enabled=true", "enabled=false"))
    check("one that the desktop switched off is told", ask("login", "2")[1] == "2\n")
    check("and it can be switched off, also twice", ask("login", "0")[1] == "0\n" and not entry.exists() and ask("login", "0")[1] == "0\n")
    check("a place that cannot be written is told", ask("login", "1", XDG_CONFIG_HOME="/proc/none")[1] == "3\n")

    # A desktop that turns from dark to light, and then says nothing for a long time.
    desk = home / "desk"
    desk.mkdir()
    (desk / "gsettings").write_text("#!/bin/sh\n[ $1 = get ] && { echo \"'prefer-dark'\"; exit; }\nprintf \"color-scheme: 'prefer\"; sleep 0.2; echo \"-light'\"; exec sleep 30\n")
    (desk / "gsettings").chmod(0o755)
    began = time.time()
    code, said = ask("look", PATH=f"{desk}:{os.environ['PATH']}", GTK_THEME="")
    check("a change of the desktop's look is heard, also in two pieces", said == "light\n", f"{code} {said}")
    check("and listening to it does not keep Vein from ending", time.time() - began < 5)

    code, said = ask("none")
    print(said, end="")
    bad |= code != 0
    keyring = os.environ.get("KEYRING") or shutil.which("gnome-keyring-daemon")
    if keyring:
        daemon = subprocess.Popen([keyring, "--foreground", "--unlock", "--components=secrets"], env=env, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        daemon.stdin.write(b"test")
        daemon.stdin.close()
        time.sleep(1.5)
        code, said = ask("secrets")
        print(said, end="")
        bad |= code != 0
        daemon.terminate()
        daemon.wait()
    else:
        print("--   no gnome-keyring here, so the keychain was not checked")
        missing = True

    check("without Orca nobody is told to listen", ask("reader")[1] == "0\n")
    for name in ["org.gnome.Orca.Service", "org.gnome.Orca1.Service"]:
        program, heard = orca(name)
        code, said = ask("reader", *WORDS)
        got = heard.read_text().split("\n")[:-1]
        check(f"{name} is found and hears every word", code == 0 and said == "1\n" and got == [*WORDS[:3], "x" * 4096], f"{code} {said} {got}")
        program.kill()
        program.wait()
    program, _ = orca("org.gnome.Orca.Service", slow=True)
    began = time.time()
    code, said = ask("reader", "one", "two")
    check("an Orca that hangs holds nothing up", code == 0 and time.time() - began < 4, f"{code} {said}")
    program.kill()
    check("a bus that is not there is no trouble", ask("reader", "one", DBUS_SESSION_BUS_ADDRESS="unix:path=/nowhere")[1] == "0\n")
# Asked for the keychain alone, nothing was checked where there is none.
sys.exit(1 if bad else 3 if missing and "keychain" in sys.argv[1:] else 0)
