#!/usr/bin/env python3
"""Quick Notes: a tiny scratchpad built with the Vein Python kit."""
import json
import os
import time

import vein_ext

app = vein_ext.App()

STARTER_NOTES = [
    {"id": "welcome", "text": "Type any note to search or save it straight from Vein", "pinned": True},
    {"id": "tips", "text": "Open the actions of a note to pin, copy, read or delete it", "pinned": False},
]


def load_notes() -> list[dict]:
    path = vein_ext.data_dir() / "notes.json"
    if not path.exists():
        return list(STARTER_NOTES)
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
        if not isinstance(data, list):
            raise ValueError("notes.json has to hold a list")
        return [n for n in data if isinstance(n, dict) and isinstance(n.get("id"), str) and isinstance(n.get("text"), str)]
    except ValueError as why:
        # Notes that cannot be read are kept beside the new ones, never overwritten.
        aside = path.with_name(f"notes.broken.{time.time_ns()}.json")
        os.replace(path, aside)
        vein_ext.log(f"{why}. Kept as {aside.name}")
        return list(STARTER_NOTES)


def save_notes(notes: list[dict]) -> None:
    target = vein_ext.data_dir() / "notes.json"
    tmp = target.with_name(f".notes.{os.getpid()}.tmp")
    fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as fh:
            fh.write(json.dumps(notes, indent=2))
        os.replace(tmp, target)
    except Exception:
        try:
            tmp.unlink(missing_ok=True)
        except Exception:
            pass
        raise


def build_list(query: str) -> vein_ext.ListView:
    q = query.strip()
    low = q.lower()
    notes = sorted(load_notes(), key=lambda n: (0 if n.get("pinned") else 1, n.get("text", "")))
    items: list[vein_ext.Item] = []

    if q and not any(n["text"].lower() == low for n in notes):
        items.append(
            vein_ext.Item(
                id="add-new",
                title=f"Save note: {q}",
                subtitle="Press Return to save locally",
                icon="➕",
                accessory="New",
                actions=[vein_ext.run_action("Save Note", f"add:{q}")],
            )
        )

    for note in notes:
        if low and low not in note["text"].lower():
            continue
        nid = note["id"]
        pinned = bool(note.get("pinned"))
        items.append(
            vein_ext.Item(
                id=nid,
                title=note["text"],
                icon="📌" if pinned else "📝",
                accessory="Pinned" if pinned else "",
                actions=[
                    vein_ext.copy_text("Copy Note", note["text"]),
                    vein_ext.push_view("Read Note", f"read:{nid}"),
                    vein_ext.run_action("Unpin" if pinned else "Pin", f"pin:{nid}"),
                    vein_ext.run_action("Delete Note", f"del:{nid}"),
                ],
            )
        )

    return vein_ext.ListView(
        title="Quick Notes",
        placeholder="Search notes or type a new one",
        empty="Type anything to save your first note.",
        live=True,
        items=items,
    )


@app.command("notes")
def open_notes() -> vein_ext.ListView:
    return build_list("")


@app.query("notes")
def query_notes(text: str) -> vein_ext.ListView:
    return build_list(text)


@app.action("notes")
def handle_action(ctx: vein_ext.ActionContext) -> vein_ext.Reply:
    notes = load_notes()
    if ctx.target.startswith("add:"):
        text = ctx.target[4:].strip()
        if text:
            notes.insert(0, {"id": str(int(time.time() * 1000)), "text": text, "pinned": False})
            save_notes(notes)
            return vein_ext.ActionResult(message="Note saved", refresh=True)
    if ctx.target.startswith("read:"):
        nid = ctx.target[5:]
        for note in notes:
            if note["id"] == nid:
                status = "Pinned note" if note.get("pinned") else "Local note"
                md = f"# Quick Note\n\n{note['text']}\n\n---\n\n> Stored privately in Vein's extension data folder ({status})."
                return vein_ext.DetailView(
                    title="Quick Note",
                    markdown=md,
                    actions=[vein_ext.copy_text("Copy Note", note["text"])],
                )
    if ctx.target.startswith("pin:"):
        nid = ctx.target[4:]
        for note in notes:
            if note["id"] == nid:
                note["pinned"] = not note.get("pinned", False)
                save_notes(notes)
                return vein_ext.ActionResult(message="Pinned" if note["pinned"] else "Unpinned", refresh=True)
    if ctx.target.startswith("del:"):
        nid = ctx.target[4:]
        save_notes([n for n in notes if n["id"] != nid])
        return vein_ext.ActionResult(message="Note deleted", refresh=True)
    return vein_ext.ActionResult(message="Done")


if __name__ == "__main__":
    app.serve()
