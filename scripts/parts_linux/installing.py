"""The shortcut that install.sh writes. Part of scripts/test-parts-linux.py."""
import os
import pty
import select
import shutil
import subprocess

from gi.repository import GLib

from desk import ROOT, Probe, base_env, check, home
from shortcut import Portal


def installing() -> None:
    own = home / "in stall"
    pack = own / "pack"
    for d in ("bin", "lib", "licences"):
        (pack / d).mkdir(parents=True)
    (pack / "bin/vein").write_text("#!/bin/sh\n")
    (pack / "bin/vein").chmod(0o755)
    (pack / "vein.png").write_bytes(b"x")
    shutil.copy(ROOT / "scripts/linux-install.sh", pack / "install.sh")
    schema, at = "org.gnome.settings-daemon.plugins.media-keys", "/org/gnome/settings-daemon/plugins/media-keys/custom-keybindings"
    # A copy of Cinnamon's, which is not installed everywhere.
    (own / "schemas").mkdir()
    (own / "schemas/c.gschema.xml").write_text("""<schemalist><schema id="org.cinnamon.desktop.keybindings" path="/org/cinnamon/desktop/keybindings/"><key name="custom-list" type="as"><default>[]</default></key></schema>
<schema id="org.cinnamon.desktop.keybindings.custom-keybinding"><key name="name" type="s"><default>''</default></key>
<key name="command" type="s"><default>''</default></key><key name="binding" type="as"><default>[]</default></key></schema></schemalist>""")
    subprocess.run(["glib-compile-schemas", str(own / "schemas")], check=True)
    env = base_env | {"HOME": str(own), "XDG_DATA_HOME": str(own / "data"), "XDG_CONFIG_HOME": str(own / "config"),
                      "GSETTINGS_BACKEND": "keyfile", "GSETTINGS_SCHEMA_DIR": str(own / "schemas"), "XDG_CURRENT_DESKTOP": "ubuntu:GNOME"}
    menu = own / "data/applications/app.vein.launcher.desktop"

    def settings(*words: str) -> str:
        return subprocess.run(["gsettings", *words], env=env, capture_output=True, text=True, check=True).stdout.strip()

    def install(answer: str, *words: str, **more: str) -> str:
        """In a terminal, as a person would."""
        end, other = pty.openpty()
        run = subprocess.Popen(["sh", str(pack / "install.sh"), *words], env=env | more, stdin=other, stdout=other, stderr=other)
        os.close(other)
        os.write(end, answer.encode())
        said = b""
        while select.select([end], [], [], 15)[0]:
            try:
                piece = os.read(end, 4096)
            except OSError:
                break
            if not piece:
                break
            said += piece
        run.wait(15)
        os.close(end)
        return said.decode().replace("\r", "") + f"[{run.returncode}]"

    menu.parent.mkdir(parents=True)
    (menu.parent / "vein.desktop").write_text("old")
    quiet = subprocess.run(["sh", str(pack / "install.sh")], env=env, stdin=subprocess.DEVNULL, capture_output=True, text=True)
    check("install: without a terminal it asks nothing and changes no shortcut",
          quiet.returncode == 0 and "[Y/n]" not in quiet.stdout and "--show" in quiet.stdout and settings("get", schema, "custom-keybindings") == "@as []", quiet)
    check("install: the file has the name that the portal wants, and the old one is gone", menu.exists() and not (menu.parent / "vein.desktop").exists())
    said = install("n\n")
    check("install: no is no", "[Y/n]" in said and settings("get", schema, "custom-keybindings") == "@as []" and said.endswith("[0]"), said)
    said = install("\n")
    key = f"{schema}.custom-keybinding:{at}/vein/"
    command = GLib.Variant.parse(None, settings("get", key, "command"), None, None).unpack()
    check("install: Return is yes", settings("get", schema, "custom-keybindings") == f"['{at}/vein/']" and settings("get", key, "binding") == "'<Alt><Shift>space'", said)
    check("install: the command can be started, also with a space in its path", GLib.shell_parse_argv(command)[1] == [str(own / ".local/opt/vein/bin/vein"), "--show"], command)
    v = Probe(**{k: env[k] for k in ("HOME", "XDG_CONFIG_HOME", "GSETTINGS_BACKEND")})
    portal = Portal("ok")
    v.ask("keys", "ALT+SHIFT+space")
    check("install: then Vein does not ask the portal too", v.until("0", "keys", "ALT+SHIFT+space") and len(portal.calls()) == 1)
    v.end()
    portal.end()
    check("install: a second time changes nothing", "there already" in install("\n") and settings("get", schema, "custom-keybindings") == f"['{at}/vein/']")
    for a in (f"{at}/custom0/", f"{at}/custom1/"):
        settings("set", f"{schema}.custom-keybinding:{a}", "name", "Files")
    settings("set", schema, "custom-keybindings", f"['{at}/custom0/', '{at}/vein/', '{at}/custom1/']")
    said = install("", "remove")
    check("install: removing takes only its own out",
          settings("get", schema, "custom-keybindings") == f"['{at}/custom0/', '{at}/custom1/']" and settings("get", key, "command") == "''" and not menu.exists() and said.endswith("[0]"), said)
    install("y\n")
    check("install: others stay when it is added", settings("get", schema, "custom-keybindings") == f"['{at}/custom0/', '{at}/custom1/', '{at}/vein/']")
    install("", "remove")
    for taken in ("<Shift><Alt>space", "<Mod1><Shift>Space"):
        settings("set", f"{schema}.custom-keybinding:{at}/custom1/", "binding", taken)
        said = install("y\n")
        check(f"install: keys that are taken as {taken} are left alone",
              "belongs to 'Files'" in said and settings("get", schema, "custom-keybindings") == f"['{at}/custom0/', '{at}/custom1/']" and said.endswith("[0]"), said)
    install("", "remove")
    cinnamon = "org.cinnamon.desktop.keybindings"
    install("y\n", XDG_CURRENT_DESKTOP="X-Cinnamon")
    vein = f"{cinnamon}.custom-keybinding:/org/cinnamon/desktop/keybindings/custom-keybindings/vein/"
    check("install: Cinnamon", settings("get", cinnamon, "custom-list") == "['vein']" and settings("get", vein, "binding") == "['<Alt><Shift>space']")
    install("", "remove", XDG_CURRENT_DESKTOP="X-Cinnamon")
    check("install: and out again", settings("get", cinnamon, "custom-list") == "@as []")
    for desk, words in {"sway": "bindsym Mod1+Shift+space exec", "Hyprland": "bind = ALT SHIFT, space, exec", "KDE": "System Settings", "XFCE": "keyboard settings"}.items():
        said = install("y\n", XDG_CURRENT_DESKTOP=desk)
        check(f"install: {desk} is only told what to do", words in said and "[Y/n]" not in said and said.endswith("[0]"), said)
    install("", "remove")
