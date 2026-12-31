#!/usr/bin/env python3
"""Example interactive Vein extension (protocol 1, JSON-RPC 2.0 over stdio).

Works identically on macOS, Windows and Linux using only the Python 3 standard library.
Demonstrates: live list search, local-filtered lists, Markdown detail pages,
built-in actions (copy, open, push, run), and persistent bookmarks in VEIN_DATA.
"""
import json
import os
import sys
import time
from pathlib import Path

TOPICS = [
    {
        "id": "ownership",
        "title": "Ownership & Zero-RC Memory",
        "subtitle": "Borrows, mut/move at call sites, linear types",
        "icon": "🔑",
        "category": "Core",
        "snippet": "let next = std.mem.take(mut slot)",
        "url": "https://blood-lang.org",
        "markdown": (
            "# Ownership & Zero-RC Memory\n\n"
            "Blood has **no lifetime syntax** and no hidden reference counting. "
            "Parameters borrow by default; callers repeat `mut` or `move` at every call site.\n\n"
            "## Everyday Rules\n\n"
            "- `let` bindings are mutable by default (never write `let mut`)\n"
            "- `.clone()` duplicates an owner; prefer `get_view` or `v[i]` to borrow\n"
            "- `linear` types (`Fd`, `IoChild`, `Channel`) must be consumed exactly once\n\n"
            "> A slice `s[a..b]` is a view. Clone it before storing in a struct or Vec.\n\n"
            "---\n\n"
            "```blood\n"
            "fn swap_out(mut items: Vec<str>) -> Vec<str> {\n"
            "    std.mem.take(mut items)\n"
            "}\n"
            "```"
        ),
    },
    {
        "id": "effects",
        "title": "Effects, Errors & Defer",
        "subtitle": "needs, fails, provide, try/catch, errdefer",
        "icon": "⚡",
        "category": "Core",
        "snippet": "fn read(p: str) -> str needs { std.sys.Fs } fails { std.sys.IoError }",
        "url": "https://blood-lang.org",
        "markdown": (
            "# Effects, Errors & Defer\n\n"
            "Every side effect and recoverable error is declared in the function signature.\n\n"
            "## Wiring Capabilities\n\n"
            "1. Declare `needs { std.sys.Fs }` on functions that touch the disk\n"
            "2. Wire concrete layers at the root (`main` or `test`) with `provide { std.sys.Host }`\n"
            "3. Handle errors with `?`, `??`, `try expr`, or `try { ... } catch { ... }`\n\n"
            "```blood\n"
            "let text = std.sys.Fs.read_text(path) ?? \"\"\n"
            "```"
        ),
    },
    {
        "id": "concurrency",
        "title": "Scoped Concurrency & Channels",
        "subtitle": "scope, fork, PoolTasks, Channel, IoChild",
        "icon": "🧵",
        "category": "Runtime",
        "snippet": "scope { let worker = fork { run(jobs, answers) } }",
        "url": "https://blood-lang.org",
        "markdown": (
            "# Scoped Concurrency & Channels\n\n"
            "Tasks are **structured**: every `fork` joins before its enclosing `scope` exits.\n\n"
            "- `std.sync.Channel.new<T>(0)` creates an unbounded MPMC FIFO channel\n"
            "- `ch.recv_timeout(ns)` sleeps with zero CPU until work or idle timeout\n"
            "- `std.sys.spawn_io` launches cross-platform child processes with full-duplex pipes\n\n"
            "> Close input channels before joining worker tasks so shutdown never hangs."
        ),
    },
    {
        "id": "ui",
        "title": "Native UI & Motion",
        "subtitle": "ui.app.Runner, View<Msg>, virtual lists, glide",
        "icon": "🎨",
        "category": "UI",
        "snippet": "let h = glide(s, \"height\", s.panel_h(), ui.motion.GLIDE, mut v)",
        "url": "https://blood-lang.org",
        "markdown": (
            "# Native UI & Motion\n\n"
            "Vein uses Blood's retained native renderer with an Elm-like loop.\n\n"
            "- `draw` only reads `State`; `update` only mutates `State` and emits `Effect`s\n"
            "- Long lists use `v.list` so only visible rows are laid out and painted\n"
            "- Animate with `glide` instead of `v.spring` so hidden windows use **0.00 s** CPU\n\n"
            "```blood\n"
            "v.row(\"item\", ui.Box { h: .Fixed(48.0), align: .Center }) { mut v =>\n"
            "    v.text(\"t\", title, style)\n"
            "}\n"
            "```"
        ),
    },
    {
        "id": "protocol",
        "title": "Vein Extension Protocol",
        "subtitle": "JSON-RPC 2.0 lines over stdin and stdout",
        "icon": "🔌",
        "category": "Vein",
        "snippet": '{"jsonrpc":"2.0","id":1,"result":{"view":"list","items":[]}}',
        "url": "https://blood-lang.org",
        "markdown": (
            "# Vein Extension Protocol\n\n"
            "Any program in any language can power interactive lists, detail views and actions "
            "inside Vein by exchanging one JSON object per line over **stdin** and **stdout**.\n\n"
            "## Methods\n\n"
            "- `open` — called when the user opens a command\n"
            "- `query` — called as the user types when `live: true`\n"
            "- `action` — called for `run` and `push` actions\n"
            "- `close` — notification when the user leaves the extension\n\n"
            "> Standard error goes straight to `extensions-logs/<name>.log`."
        ),
    },
]

RULES = [
    ("A1", "One direction", "Msg -> update(State) -> Effect; never mutate in draw"),
    ("A2", "Pure core", "Only app/, platform/ and listed IO files touch the computer"),
    ("P1", "Cross-platform", "Shared code never checks OS or names OS-specific paths"),
    ("U2", "Zero idle CPU", "Animate with glide, never v.spring directly in the panel"),
    ("V5", "Safe extensions", "External code runs in its own process and asks before first run"),
]


def data_file() -> Path:
    base = Path(os.environ.get("VEIN_DATA", "."))
    base.mkdir(parents=True, exist_ok=True)
    return base / "bookmarks.json"


def load_bookmarks() -> set[str]:
    path = data_file()
    if not path.exists():
        return set()
    try:
        return {m for m in json.loads(path.read_text(encoding="utf-8")) if isinstance(m, str)}
    except (ValueError, TypeError):
        # What cannot be read is kept beside the new file, never overwritten.
        os.replace(path, path.with_name(f"bookmarks.broken.{time.time_ns()}.json"))
        return set()


def save_bookmarks(marks: set[str]) -> None:
    # When this fails, the error goes to the user as the answer.
    target = data_file()
    tmp = target.with_name(f".bookmarks.{os.getpid()}.tmp")
    fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w", encoding="utf-8") as fh:
        fh.write(json.dumps(sorted(marks)))
    os.replace(tmp, target)


def make_topic_item(topic: dict, marks: set[str]) -> dict:
    starred = topic["id"] in marks
    mark_label = "Remove Bookmark" if starred else "Bookmark Topic"
    acc = f"★ {topic['category']}" if starred else topic["category"]
    return {
        "id": topic["id"],
        "title": topic["title"],
        "subtitle": topic["subtitle"],
        "icon": topic["icon"],
        "accessory": acc,
        "actions": [
            {"title": "Read Guide", "do": "push", "target": f"detail:{topic['id']}"},
            {"title": "Copy Snippet", "do": "copy", "target": topic["snippet"]},
            {"title": mark_label, "do": "run", "target": f"toggle:{topic['id']}"},
            {"title": "Open blood-lang.org", "do": "open", "target": topic["url"]},
        ],
    }


def guide_list(query: str) -> dict:
    marks = load_bookmarks()
    q = query.strip().lower()
    matched = [
        t for t in TOPICS
        if not q or q in t["title"].lower() or q in t["subtitle"].lower() or q in t["category"].lower()
    ]
    matched.sort(key=lambda t: (0 if t["id"] in marks else 1, t["title"]))
    return {
        "view": "list",
        "title": "Blood Reference",
        "placeholder": "Search Blood & Vein topics",
        "empty": "No topic matches that search.",
        "live": True,
        "items": [make_topic_item(t, marks) for t in matched],
    }


def checklist_view() -> dict:
    return {
        "view": "list",
        "title": "Standards Checklist",
        "placeholder": "Filter Vein rules",
        "empty": "No rule matches that filter.",
        "live": False,
        "items": [
            {
                "id": code,
                "title": f"{code} — {title}",
                "subtitle": desc,
                "icon": "✅",
                "accessory": "Rule",
                "markdown": f"# {code}: {title}\n\n{desc}",
                "actions": [
                    {"title": "Copy Rule", "do": "copy", "target": f"{code}: {title} — {desc}"},
                    {"title": "View Details", "do": "push", "target": ""},
                ],
            }
            for code, title, desc in RULES
        ],
    }


def handle(req: dict) -> dict | None:
    method = req.get("method", "")
    params = req.get("params") or {}
    cmd = params.get("command", "guide")
    if method == "close":
        return None
    if method == "open":
        return checklist_view() if cmd == "checklist" else guide_list("")
    if method == "query":
        return guide_list(params.get("text", ""))
    if method == "action":
        target = params.get("target", "")
        if target.startswith("detail:"):
            tid = target[len("detail:"):]
            for topic in TOPICS:
                if topic["id"] == tid:
                    return {
                        "view": "detail",
                        "title": topic["title"],
                        "markdown": topic["markdown"],
                        "actions": [
                            {"title": "Copy Snippet", "do": "copy", "target": topic["snippet"]},
                            {"title": "Open blood-lang.org", "do": "open", "target": topic["url"]},
                        ],
                    }
        if target.startswith("toggle:"):
            tid = target[len("toggle:"):]
            marks = load_bookmarks()
            if tid in marks:
                marks.remove(tid)
                msg = "Bookmark removed"
            else:
                marks.add(tid)
                msg = "Topic bookmarked"
            save_bookmarks(marks)
            return {"message": msg, "close": False, "refresh": True}
    return {"message": "Done", "close": False}


def main() -> None:
    # Vein speaks UTF-8 on every system.
    sys.stdin.reconfigure(encoding="utf-8")
    sys.stdout.reconfigure(encoding="utf-8")
    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        req_id = None
        try:
            req = json.loads(line)
            req_id = req.get("id")
            result = handle(req)
            if req_id is not None and result is not None:
                sys.stdout.write(json.dumps({"jsonrpc": "2.0", "id": req_id, "result": result}) + "\n")
                sys.stdout.flush()
        except Exception as exc:
            sys.stderr.write(f"blood-reference error: {exc}\n")
            sys.stderr.flush()
            if req_id is not None:
                sys.stdout.write(json.dumps({"jsonrpc": "2.0", "id": req_id, "error": {"code": -1, "message": str(exc)}}) + "\n")
                sys.stdout.flush()


if __name__ == "__main__":
    main()
