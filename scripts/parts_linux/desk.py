"""What every check of the native parts for Linux needs: the probe, and saying what was seen. Part of scripts/test-parts-linux.py."""
import os
import shutil
import subprocess
import sys
import time
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
PARTS = ["programs", "events", "media", "bus", "shortcut", "icons", "pictures", "glass", "secret", "whisper", "dictate", "drag", "tabs", "expand"]
counts = [0, 0]
home = probe_at = Path()
base_env: dict[str, str] = {}


def set_up(temp: str, guarded: bool) -> None:
    """Has to come before the checks are imported, which take these names over."""
    global home, probe_at, base_env
    home, probe_at = Path(temp), Path(temp) / "probe"
    guard = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all"] if guarded else []
    parts = [str(ROOT / f"src/platform/linux/{p}.c") for p in PARTS]
    built = subprocess.run(["clang", "-std=gnu23", "-g", *guard, "-Wall", "-Wextra", "-Werror", "-o", str(probe_at), str(ROOT / "scripts/linux-parts-probe.c"), *parts, "-lpthread", "-lxcb"])
    if built.returncode:
        sys.exit(1)
    (home / "run").mkdir(mode=0o700)
    base_env = {k: v for k, v in os.environ.items() if not k.startswith("VEIN_") and k not in ("WAYLAND_DISPLAY", "DISPLAY", "XDG_CURRENT_DESKTOP")}
    base_env |= {"HOME": temp, "XDG_CONFIG_HOME": f"{temp}/config", "XDG_DATA_HOME": f"{temp}/data", "XDG_RUNTIME_DIR": f"{temp}/run", "GSETTINGS_BACKEND": "memory"}
    base_env["LSAN_OPTIONS"] = f"suppressions={temp}/leaks"
    # These libraries keep some things for the life of a program.
    (home / "leaks").write_text("leak:libfontconfig\nleak:libglib-2.0\nleak:libgobject-2.0\nleak:libpango\nleak:librsvg\n")
    (home / "trouble").touch()


def check(what: str, ok: bool, more: object = "") -> None:
    counts[not ok] += 1
    print("ok  " if ok else "FAIL", what, "" if ok else f"[{str(more)[:400]}]", flush=True)


def png(w: int, h: int, colour: tuple[int, int, int, int]) -> bytes:
    def chunk(name: bytes, data: bytes) -> bytes:
        return len(data).to_bytes(4, "big") + name + data + zlib.crc32(name + data).to_bytes(4, "big")
    rows = b"".join(b"\0" + bytes(colour) * w for _ in range(h))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", w.to_bytes(4, "big") + h.to_bytes(4, "big") + b"\x08\x06\0\0\0") + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")


def like(said: str, wanted: str) -> bool:
    """Cairo keeps colours multiplied with how solid they are, so a colour that can be seen through comes back a step beside itself."""
    return said in (wanted, wanted.replace("c8", "c7"))


class Probe:
    """The native code in a process of its own, asked line by line."""

    def __init__(self, **env: str):
        self.took = 0
        self.run = subprocess.Popen([str(probe_at)], env=base_env | env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=open(home / "trouble", "ab"), text=True)

    def ask(self, *words: object) -> str:
        self.run.stdin.write("\t".join(map(str, words)) + "\n")
        self.run.stdin.flush()
        said, took = self.run.stdout.readline().rstrip("\n").rsplit("\t", 1)
        self.took = int(took)
        return said

    def until(self, wanted: str, *words: object, tries: int = 60) -> bool:
        for _ in range(tries):
            if self.ask(*words) == wanted:
                return True
            time.sleep(0.1)
        return False

    def end(self) -> int:
        self.run.stdin.close()
        return self.run.wait(20)
