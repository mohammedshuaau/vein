"""The shortcut through the desktop's portal. Part of scripts/test-parts-linux.py."""
import json
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from gi.repository import Gio, GLib

from desk import Probe, check, home


PORTAL = """
import sys, os, json
from gi.repository import Gio, GLib
how, log = sys.argv[1], open(sys.argv[2], "a")
faces = '''<node><interface name="org.freedesktop.host.portal.Registry"><method name="Register"><arg type="s" direction="in"/><arg type="a{sv}" direction="in"/></method></interface>
<interface name="org.freedesktop.portal.GlobalShortcuts"><method name="CreateSession"><arg type="a{sv}" direction="in"/><arg type="o" direction="out"/></method>
<method name="ListShortcuts"><arg type="o" direction="in"/><arg type="a{sv}" direction="in"/><arg type="o" direction="out"/></method>
<method name="BindShortcuts"><arg type="o" direction="in"/>
<arg type="a(sa{sv})" direction="in"/><arg type="s" direction="in"/><arg type="a{sv}" direction="in"/><arg type="o" direction="out"/></method></interface></node>'''
registry, shortcuts = Gio.DBusNodeInfo.new_for_xml(faces).interfaces
root, last = "/org/freedesktop/portal/desktop", {}
def write(*what): log.write(json.dumps(what) + "\\n"); log.flush()
def called(bus, sender, path, face, method, args, call):
    given = args.unpack()
    write(method, sender, given)
    if method == "Register": call.return_value(None); return
    where = sender[1:].replace(".", "_")
    request = f"{root}/request/{where}/{given[-1]['handle_token']}"
    code, more = 0, {}
    known = [("open", {"description": GLib.Variant("s", "Open Vein"), "trigger_description": GLib.Variant("s", "Alt+Shift+Space")})]
    if method == "CreateSession": last.update(to=sender, session=f"{root}/session/{where}/{given[0]['session_handle_token']}"); more = {"session_handle": GLib.Variant("s", last["session"])}
    if method == "ListShortcuts": more = {"extra": GLib.Variant("(ia{sv})", (1, {"x": GLib.Variant("as", ["y"])})), "shortcuts": GLib.Variant("a(sa{sv})", known if how == "known" else [])}
    if method == "BindShortcuts": code, more = (1, {}) if how == "refuse" else (0, {"shortcuts": GLib.Variant("a(sa{sv})", known)})
    tell = lambda: bus.emit_signal(sender, request, "org.freedesktop.portal.Request", "Response", GLib.Variant("(ua{sv})", (code, more)))
    # The answer may come before the call itself is answered.
    if how == "early": tell(); call.return_value(GLib.Variant("(o)", (request,))); return
    call.return_value(GLib.Variant("(o)", (request,)))
    if how != "silent" or method != "BindShortcuts": tell()
def order(fd, why):
    line = os.read(0, 100).decode().split()
    if not line: loop.quit(); return False
    for word in line:
        session = last["session"] + ("x" if word == "other" else "")
        if word == "close": bus.emit_signal(last["to"], session, "org.freedesktop.portal.Session", "Closed", GLib.Variant("(a{sv})", ({},)))
        else: bus.emit_signal(last["to"], root, shortcuts.name, "Activated", GLib.Variant("(osta{sv})", (session, "open" if word != "wrong" else "quit", 5, {})))
    write("told")
    return True
bus = Gio.bus_get_sync(Gio.BusType.SESSION)
if how != "old": bus.register_object(root, registry, called, None, None)
if how != "nothing": bus.register_object(root, shortcuts, called, None, None)
Gio.bus_own_name_on_connection(bus, "org.freedesktop.portal.Desktop", 0, lambda *a: write("up"), None)
loop = GLib.MainLoop()
GLib.unix_fd_add_full(0, 0, GLib.IOCondition.IN | GLib.IOCondition.HUP, order)
loop.run()
"""


class Portal:
    def __init__(self, how: str):
        self.log = Path(tempfile.mkstemp(dir=home)[1])
        self.run = subprocess.Popen([sys.executable, "-W", "ignore", "-c", PORTAL, how, str(self.log)], stdin=subprocess.PIPE, text=True)
        self.wait("up")

    def calls(self) -> list:
        return [json.loads(line) for line in self.log.read_text().splitlines()]

    def wait(self, name: str, count: int = 1) -> bool:
        for _ in range(100):
            if [c[0] for c in self.calls()].count(name) >= count:
                time.sleep(0.05)
                return True
            time.sleep(0.05)
        return False

    def tell(self, *words: str) -> None:
        before = [c[0] for c in self.calls()].count("told")
        self.run.stdin.write(" ".join(words) + "\n")
        self.run.stdin.flush()
        self.wait("told", before + 1)

    def end(self) -> None:
        self.run.kill()
        self.run.wait()


def the_shortcut() -> None:
    keys = "ALT+SHIFT+space"
    names = lambda p: [c[0] for c in p.calls() if c[0] not in ("up", "told")]
    portal, v = Portal("ok"), Probe()
    answer = v.ask("keys", keys)
    check("asking for a shortcut does not wait", answer == "1" and v.took < 20, (answer, v.took))
    portal.wait("BindShortcuts")
    check("the portal hears four calls in their order", names(portal) == ["Register", "CreateSession", "ListShortcuts", "BindShortcuts"], names(portal))
    calls = {c[0]: c for c in portal.calls()}
    check("Vein says who it is", calls["Register"][2] == ["app.vein.launcher", {}], calls["Register"])
    check("and what it wants", calls["BindShortcuts"][2][1:3] == [[["open", {"description": "Open Vein", "preferred_trigger": keys}]], ""], calls["BindShortcuts"])
    v.ask("events", 100)
    portal.tell("press", "press")
    check("a press opens Vein", v.ask("events", 200).startswith("toggle 1"), "")
    portal.tell("other", "wrong")
    check("another session and another shortcut do not", v.ask("events", 200).startswith("toggle 0"))
    session = calls["ListShortcuts"][2][0]
    Gio.bus_get_sync(Gio.BusType.SESSION).emit_signal(calls["Register"][1], "/org/freedesktop/portal/desktop", "org.freedesktop.portal.GlobalShortcuts", "Activated", GLib.Variant("(osta{sv})", (session, "open", 5, {})))
    check("nor does a program that claims to be the portal", v.ask("events", 200).startswith("toggle 0"))
    v.ask("cpu", 100)
    spent = float(v.ask("cpu", 3000))
    check(f"waiting uses no processor time: {spent} ms in 3 s", spent < 1.5)
    v.ask("keys", keys)
    time.sleep(0.2)
    check("asked again with the same keys it only answers", len(names(portal)) == 4)
    v.ask("keys", "CTRL+ALT+v")
    portal.wait("BindShortcuts", 2)
    again = [c for c in portal.calls() if c[0] == "BindShortcuts"][-1]
    check("other keys are asked for anew, on another connection", again[2][1][0][1]["preferred_trigger"] == "CTRL+ALT+v" and again[1] != calls["Register"][1], again)
    portal.tell("press")
    check("and work", v.ask("events", 200).startswith("toggle 1"))
    portal.end()
    time.sleep(0.3)
    portal = Portal("ok")
    check("a portal that comes back is asked again", portal.wait("BindShortcuts") and names(portal)[0] == "Register", names(portal))
    portal.tell("press")
    check("and opens Vein", v.ask("events", 200).startswith("toggle 1"))
    portal.tell("close")
    check("a session that the desktop closes is asked for again", portal.wait("BindShortcuts", 2), names(portal))
    v.ask("keys", "")
    time.sleep(0.3)
    portal.tell("press")
    check("without keys it lets go", v.ask("events", 200).startswith("toggle 0"))
    check("and ends", v.end() == 0)
    portal.end()

    portal, v = Portal("refuse"), Probe()
    v.ask("keys", keys)
    portal.wait("BindShortcuts")
    check("a user who says no is heard", v.until("-1", "keys", keys), names(portal))
    portal.end()
    portal = Portal("ok")
    time.sleep(0.5)
    check("and not asked again by a portal that comes back", names(portal) == [], names(portal))
    v.ask("keys", "CTRL+ALT+v")
    check("but for other keys", portal.wait("BindShortcuts") and v.ask("keys", "CTRL+ALT+v") == "1")
    v.end()
    portal.end()

    for how, wanted, what in [("known", 3, "a shortcut that the desktop knows is not asked for again"), ("old", 3, "a portal that does not register programs"), ("early", 4, "an answer before the answer")]:
        portal, v = Portal(how), Probe()
        v.ask("keys", keys)
        portal.wait("BindShortcuts" if how != "known" else "ListShortcuts")
        time.sleep(0.2)
        portal.tell("press")
        check(what, len(names(portal)) == wanted and v.ask("events", 200).startswith("toggle 1"), names(portal))
        v.end()
        portal.end()

    portal, v = Portal("nothing"), Probe()
    v.ask("keys", keys)
    check("a portal without shortcuts is told", v.until("0", "keys", keys))
    v.end()
    portal.end()
    v = Probe()
    v.ask("keys", keys)
    check("no portal at all is told", v.until("0", "keys", keys))
    portal = Portal("ok")
    check("one that comes later is asked", portal.wait("BindShortcuts") and v.ask("keys", keys) == "1")
    v.end()
    portal.end()
    without = {"a bus that is not there": {"DBUS_SESSION_BUS_ADDRESS": "unix:path=/nowhere"}, "no bus in sight": {"DBUS_SESSION_BUS_ADDRESS": "", "XDG_RUNTIME_DIR": ""},
               "a copy of Vein for tests": {"VEIN_PASTEBOARD": "vein.test"}}
    for what, env in without.items():
        v = Probe(**env)
        v.ask("keys", keys)
        check(f"{what} gives none", v.until("0", "keys", keys))
        v.end()
    v = Probe()
    check("keys that are none are refused", [v.ask("keys", k) for k in ["a b", "x" * 65, "'", "é"]] == ["0"] * 4)
    check(f"random bytes from the bus do no harm, {v.ask('garble', 200000)} of 200000 made sense", v.run.poll() is None)
    check("what no program can do is said", v.ask("cannot") == "-2 -2 -2 0 0")
    check("and all of it ends", v.end() == 0)
