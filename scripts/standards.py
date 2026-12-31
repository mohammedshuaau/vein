#!/usr/bin/env python3
"""Checks the style of the code and that its layers stay apart. Each finding says what to do. The letters and numbers are only names for the rules."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
# All code is in src/, a folder for each subject. The paths of code below are seen from there.
SRC = ROOT / "src"
CODE = sorted(p.name for p in SRC.iterdir() if p.is_dir())
# Folders and files that may touch the computer (rule A2).
OUTSIDE = ("app/", "platform/", "scripting/run.blood", "links/folder.blood", "clipboard/store.blood")
problems: list[str] = []


def fail(rule: str, where: str, what: str) -> None:
    inside = "src/" if (SRC / where.split(":")[0]).exists() else ""
    problems.append(f"{rule}  {inside}{where}: {what}")


def uncommented(text: str) -> str:
    return re.sub(r"(?m)^\s*//.*$", "", text)


files = {p.relative_to(SRC).as_posix(): p.read_text(encoding="utf-8") for d in CODE for p in sorted((SRC / d).rglob("*.blood"))}
for name, text in files.items():
    test, code, lines = name.endswith("_tests.blood"), uncommented(text), text.splitlines()
    if not lines or not lines[0].startswith("/// "):
        fail("S1", name, "the first line must say what the file is for (///)")
    if "\nnamespace vein\n" not in text:
        fail("S1", name, "must be in the namespace vein")
    if len(lines) > (400 if test else 350):
        fail("S2", name, f"{len(lines)} lines; split it by subject")
    for n, line in enumerate(lines, 1):
        if len(line) > 220:
            fail("S3", f"{name}:{n}", f"{len(line)} characters; 220 at most")
        if line != line.rstrip() or "\t" in line:
            fail("S3", f"{name}:{n}", "space at the end, or a tab")
    if re.search(r"\b(TODO|FIXME|XXX|HACK)\b", text):
        fail("S4", name, "open work belongs in an issue")
    if test:
        continue
    if not name.startswith(OUTSIDE):
        if re.search(r"\bneeds \{", code) or "std.sys." in code:
            fail("A2", name, "only app/, platform/ and the listed files may touch the computer")
        if "Native." in code:
            fail("A2", name, "calls Native")
    if name.startswith("core/") and name != "core/quick.blood" and "page = .Ask" in code:
        fail("A5", name, "open questions with State.ask_about (core/quick.blood), which also leaves a skin that is only tried on")
    if not name.startswith("platform/"):
        if re.search(r"Safari|/Applications/|/private/tmp/|/Library/|/Volumes/|Stage Manager|Native\.press\(", code):
            fail("P1", name, "move desktop-specific paths, examples or native test input to platform/")
        if re.search(r"Accessibility|System Settings|Login Items|Touch ID|Spotlight|DS_Store|Thumbs\.db|osascript|powershell|Recycle Bin|\bTrash\b|Vein\.app", code) and name != "find/ignore.blood":
            fail("P1", name, "names something of one system; ask platform/words.blood")
        if "std.os.target" in code:
            fail("P1", name, "asks which system it runs on; add a function to platform/system.blood")
        if not name.startswith("app/") and re.search(r"Finder|Explorer|macOS|/Applications|com\.apple\.|homebrew|AppData|[⌘⌥⇧⌃]", code):
            fail("P1", name, "a fact about one system; it belongs in platform/")
    if name.startswith(("ui/", "app/")) and "v.spring(" in code and name not in ("ui/parts.blood", "ui/settings.blood"):
        fail("U2", name, "use glide (ui/parts.blood), so that nothing animates while hidden")
    if "ui.kit.spinner(" in code and name != "ui/parts.blood":
        fail("U2", name, "use wait_mark (ui/parts.blood), which stands still while hidden")
for folder in CODE:
    if folder not in ("app", "platform") and not list((SRC / folder).glob("*_tests.blood")):
        fail("T1", folder, "has no tests")

native = files["platform/native.blood"]
wanted = set(re.findall(r'= "(vein_\w+)"', native))
for system in [p for p in (SRC / "platform").iterdir() if p.is_dir()]:
    source = "\n".join(p.read_text(encoding="utf-8") for p in system.glob("*") if p.suffix in (".m", ".c"))
    for name in sorted(wanted):
        if not re.search(rf"^\w[\w ]*\b{name}\(", source, re.M):
            fail("P2", f"platform/{system.name}", f"{name} is missing")

for name, text in files.items():
    if name != "scripting/run.blood" and re.search(r"VEIN_VERSION=\d", text):
        fail("R1", name, "has a version of its own; use VERSION_LINE from scripting/run.blood")

versions = {
    "package.blood": re.search(r'version: "([\d.]+)"', (ROOT / "package.blood").read_text(encoding="utf-8")),
    "scripts/build-mac.sh": re.search(r"ShortVersionString</key><string>([\d.]+)<", (ROOT / "scripts/build-mac.sh").read_text(encoding="utf-8")),
    "src/scripting/run.blood": re.search(r"VEIN_VERSION=([\d.]+)", files["scripting/run.blood"]),
    "CHANGELOG.md": re.search(r"^## ([\d.]+)", (ROOT / "CHANGELOG.md").read_text(encoding="utf-8"), re.M),
}
if len({m[1] if m else None for m in versions.values()}) != 1:
    fail("R1", "version", ", ".join(f"{k} {m[1] if m else 'none'}" for k, m in versions.items()))

licence = ROOT / "LICENSE"
if not licence.exists() or "MIT License" not in licence.read_text(encoding="utf-8"):
    fail("O3", "LICENSE", "must hold the MIT licence, which the maintainers chose")

shared = [p for p in ROOT.rglob("*") if p.is_file() and p.suffix in (".blood", ".m", ".c", ".h", ".md", ".mdc", ".sh", ".ps1", ".py", ".json", ".swift", ".js", ".ts", ".rs", ".txt", ".entitlements", "")
          and not any(part in (".blood", "build", "Vein.app", ".git", "docs") for part in p.relative_to(ROOT).parts[:-1])]
for path in shared:
    # Private notes of whoever works here are not part of the project, and neither is the file `.git` of a worktree.
    if path.name in ("standards.py", ".git") or path.name.endswith(".local.md") or path.name in ("AGENTS.md", "HANDOFF.md"):
        continue
    found = re.search(r"/Users/\w+|C:\\Users\\\w+|\b192\.168\.\d+\.\d+|[\w.]+@(gmail|icloud|outlook)\.\w+|\bsk-[A-Za-z0-9]{16,}|BEGIN [A-Z ]*PRIVATE KEY", path.read_text(encoding="utf-8", errors="ignore"))
    if found:
        fail("O1", path.relative_to(ROOT).as_posix(), f"private or personal: {found[0][:24]}")

for line in problems:
    print(line)
sys.exit(1 if problems else 0)
