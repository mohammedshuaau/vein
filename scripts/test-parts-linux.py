#!/usr/bin/env python3
"""Checks the native parts for Linux that speak with the desktop: the shortcut through its portal, pictures of apps, the blur, passwords, dictation, and the
shortcut that install.sh writes. Portal, password windows, recorder and whisper are stand-ins, and the home, the message bus and the display are its own, so
nothing of the user is touched, nothing is recorded and no window opens. Needs clang, python3-gi, dbus, gsettings with GNOME's schemas, Xvfb and libxcb.

    scripts/test-parts-linux.py [plain]     `plain` leaves out the checks of memory, which use some processor time of their own
"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

if os.environ.get("VEIN_OWN_BUS") != "1":
    # A bus that starts no programs by itself, or the real portal of this system would answer.
    with tempfile.NamedTemporaryFile("w", suffix=".conf") as rules:
        rules.write("""<busconfig><type>session</type><listen>unix:tmpdir=/tmp</listen><auth>EXTERNAL</auth>
<policy context="default"><allow send_destination="*" eavesdrop="true"/><allow eavesdrop="true"/><allow own="*"/></policy></busconfig>""")
        rules.flush()
        run = ["dbus-run-session", f"--config-file={rules.name}", "--", sys.executable, "-W", "ignore", __file__, *sys.argv[1:]]
        sys.exit(subprocess.run(run, env={**os.environ, "VEIN_OWN_BUS": "1"}).returncode)

sys.path.insert(0, str(Path(__file__).resolve().parent / "parts_linux"))
import desk  # noqa: E402

with tempfile.TemporaryDirectory(prefix="vein-parts-") as temp:
    desk.set_up(temp, "plain" not in sys.argv[1:])
    from dictation import dictation
    from installing import installing
    from pictures import pictures
    from shortcut import the_shortcut
    from windows import passwords, the_blur

    for part in (the_shortcut, pictures, passwords, dictation, the_blur, installing):
        part()
    trouble = (Path(temp) / "trouble").read_text()
    desk.check("no trouble with memory", "ERROR" not in trouble and "runtime error" not in trouble, trouble)
print(f"{desk.counts[0]} passed, {desk.counts[1]} failed")
sys.exit(1 if desk.counts[1] else 0)
