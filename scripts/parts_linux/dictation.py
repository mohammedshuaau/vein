"""Dictation. Part of scripts/test-parts-linux.py."""
import os
import subprocess
import sys
import time
from pathlib import Path

from desk import Probe, check, home


def dictation() -> None:
    tools, run, noted = home / "speech", home / "voice-run", home / "voice-noted"
    tools.mkdir()
    run.mkdir(mode=0o700)
    model = home / "speech-data/vein/speech"

    def tool(name: str, body: str) -> None:
        (tools / name).write_text(f"#!{sys.executable}\nimport os, signal, sys, time\nnoted = {str(noted)!r}\n{body}\n")
        (tools / name).chmod(0o755)

    recorder = """
file = [a for a in sys.argv[1:] if a.endswith(".wav")][0]
open(noted, "w").write(f"{os.getpid()} {file}")
def end(*a): open(file, "wb").write(b"RIFF" + b"x" * SIZE); sys.exit(0)
signal.signal(signal.SIGINT, end)
while True: time.sleep(9)"""
    whisper = "open(noted, 'a').write('|' + ' '.join(sys.argv[1:]) + '|' + open(sys.argv[4], 'rb').read(4).decode())\nprint(' Hello there.\\n [BLANK_AUDIO]\\n  It is [me], Vein. ')"
    env = {"PATH": str(tools), "XDG_RUNTIME_DIR": str(run), "XDG_DATA_HOME": str(home / "speech-data"), "LANG": "nl_NL.UTF-8", "LC_ALL": "", "LC_CTYPE": ""}
    wait = lambda: [time.sleep(0.05) for _ in range(100) if not noted.exists() or not noted.read_text()]
    left = lambda: [p.name for p in run.iterdir()]
    v = Probe(**env)
    check("dictation: nothing at first", v.ask("words") == "")
    check("dictation: what is missing is named: a recorder", v.ask("dictate", 1, "") == "-2" and "pw-record" in v.ask("words") and v.ask("words").startswith("bad|"))
    tool("pw-record", recorder.replace("SIZE", "9000"))
    check("dictation: whisper.cpp", v.ask("dictate", 1, "") == "-2" and "whisper-cli" in v.ask("words"))
    tool("whisper-cli", whisper)
    check("dictation: a model", v.ask("dictate", 1, "") == "-2" and "speech model" in v.ask("words"))
    model.mkdir(parents=True)
    (model / "ggml-silero-v5.bin").write_text("x")
    check("dictation: one that only hears whether somebody speaks is none", v.ask("dictate", 1, "") == "-2")
    (model / "ggml-base.en-q5_1.bin").write_text("x")
    check("dictation: an English model for another language", v.ask("dictate", 1, "") == "-3" and v.ask("dictate", 1, "nl-NL") == "-3" and "only English" in v.ask("words"))
    check("dictation: no language at all", v.ask("dictate", 1, "--help") == "-3")
    check("dictation: it begins at once", v.ask("dictate", 1, "en-US") == "1" and v.took < 50 and v.ask("words") == "on|")
    check("dictation: and not twice", v.ask("dictate", 1, "en-US") == "0")
    wait()
    file = Path(noted.read_text().split()[1])
    check("dictation: only the user can see the folder", file.parent.stat().st_mode & 0o77 == 0 and file.parent.parent == run)
    v.ask("events", 0)
    check("dictation: it ends", v.ask("dictate", 0, "") == "1" and v.until("done|Hello there. It is [me], Vein.", "words"), v.ask("words"))
    check("dictation: that is told once", v.ask("events", 100).endswith("spoken 1"))
    said = noted.read_text().split("|")
    check("dictation: whisper.cpp gets the file, the model and the language", said[1:] == [f"-m {model}/ggml-base.en-q5_1.bin -f {file} -l en -nt -np", "RIFF"], said)
    check("dictation: the recording is gone", left() == [])
    os.utime(model / "ggml-base.en-q5_1.bin", (1, 1))
    (model / "ggml-small.bin").write_text("x")
    noted.unlink()
    v.ask("dictate", 1, "")
    wait()
    v.ask("events", 0)
    check("dictation: throwing away forgets it", v.ask("dictate", 2, "") == "1" and v.ask("words") == "" and v.ask("events", 700).endswith("spoken 0") and left() == [] and "|" not in noted.read_text())
    noted.unlink()
    v.ask("dictate", 1, "")
    wait()
    v.ask("dictate", 0, "")
    v.until("done|Hello there. It is [me], Vein.", "words")
    check("dictation: the newest model, and the user's own language", "/ggml-small.bin " in noted.read_text() and " -l nl " in noted.read_text(), noted.read_text())
    tool("whisper-cli", "sys.exit(3)")
    noted.unlink()
    v.ask("dictate", 1, "")
    wait()
    v.ask("dictate", 0, "")
    check("dictation: a whisper.cpp that fails is told", v.until("bad|whisper.cpp could not read the recording. The speech model may not fit it.", "words") and left() == [])
    tool("whisper-cli", "time.sleep(600)")
    noted.unlink()
    v.ask("dictate", 1, "")
    wait()
    v.ask("dictate", 0, "")
    time.sleep(0.4)
    check("dictation: one that takes long is still on", v.ask("words") == "on|")
    v.ask("dictate", 2, "")
    time.sleep(1.2)
    check("dictation: and can be thrown away", left() == [] and subprocess.run(["pgrep", "-f", str(tools / "whisper-cli")], stdout=subprocess.DEVNULL).returncode == 1)
    # A sound system that does not run, and then a recorder of another one.
    tool("pw-record", "sys.exit(1)")
    v.ask("dictate", 1, "")
    check("dictation: without a microphone it says so", v.until("bad|Nothing could be recorded. Is a microphone connected?", "words"), v.ask("words"))
    tool("arecord", recorder.replace("SIZE", "50"))
    noted.unlink()
    v.ask("dictate", 1, "")
    wait()
    v.ask("dictate", 0, "")
    check("dictation: the next recorder is tried, and silence gives no words", v.until("done|", "words"), v.ask("words"))
    noted.unlink()
    v.ask("dictate", 1, "")
    wait()
    v.ask("cpu", 100)
    spent = float(v.ask("cpu", 2000))
    check(f"dictation: Vein itself uses {spent} ms of processor time in 2 s of recording", spent < 1.5)
    check("dictation: quitting leaves nothing behind", v.end() == 0 and left() == [], left())
    noted.unlink()
    v = Probe(**env)
    v.ask("dictate", 1, "")
    wait()
    v.run.kill()
    v.run.wait()
    time.sleep(0.3)
    check("dictation: nobody goes on listening when Vein is ended by force", not Path(f"/proc/{noted.read_text().split()[0]}").exists())
    check("dictation: a folder stays then", len(left()) == 1, left())
    v = Probe(**env)
    noted.unlink()
    v.ask("dictate", 1, "")
    wait()
    check("dictation: and goes with the next time", len(left()) == 1 and str(v.run.pid) in left()[0], left())
    v.end()
    v = Probe(**env | {"VEIN_PASTEBOARD": "vein.test"})
    check("dictation: a copy of Vein for tests never listens", v.ask("dictate", 1, "") == "-2")
    v.end()
