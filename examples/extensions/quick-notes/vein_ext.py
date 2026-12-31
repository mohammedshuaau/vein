"""Zero-dependency Python kit for building interactive Vein extensions (protocol 1).

Copy this file into your extension folder or install `kits/python` in editable mode.
Works identically on macOS, Windows and Linux with Python 3.10+.
"""
from __future__ import annotations

from dataclasses import dataclass, field
import json
import os
from pathlib import Path
import sys
from typing import Callable, TextIO

PROTOCOL_VERSION = 1


def data_dir() -> Path:
    """Private folder Vein provides for this extension (`VEIN_DATA`)."""
    path = Path(os.environ.get("VEIN_DATA", "."))
    path.mkdir(parents=True, exist_ok=True)
    return path


def prefs_file() -> Path:
    """Path to the extension preferences JSON file (`VEIN_PREFS_FILE`)."""
    raw = os.environ.get("VEIN_PREFS_FILE", "")
    return Path(raw) if raw else data_dir() / "prefs.json"


def storage_file() -> Path:
    """Path to the extension local storage JSON file (`VEIN_STORAGE_FILE`)."""
    raw = os.environ.get("VEIN_STORAGE_FILE", "")
    return Path(raw) if raw else data_dir() / "kv.json"


def is_dark() -> bool:
    """Whether Vein is currently drawing in dark appearance."""
    return os.environ.get("VEIN_DARK", "1") == "1"


def vein_version() -> str:
    """Running Vein version string, or empty outside Vein."""
    return os.environ.get("VEIN_VERSION", "")


def extension_name() -> str:
    """Current extension name (`VEIN_EXTENSION`)."""
    return os.environ.get("VEIN_EXTENSION", "")


def needed_folder(name: str) -> Path:
    """The folder of an extension that this one names under `needs`."""
    return Path(json.loads(os.environ.get("VEIN_NEEDS") or "{}")[name])


def log(message: str, stderr: TextIO | None = None) -> None:
    """Writes a line to stderr (saved to `extensions-logs/<name>.log`), never touching stdout."""
    stream = stderr if stderr is not None else sys.stderr
    stream.write(f"{message}\n")
    stream.flush()


@dataclass
class Action:
    title: str
    do: str
    target: str = ""
    icon: str = ""

    def to_dict(self) -> dict:
        out: dict = {"title": self.title, "do": self.do, "target": self.target}
        if self.icon:
            out["icon"] = self.icon
        return out


def open_url(title: str, target: str, icon: str = "") -> Action:
    return Action(title=title, do="open", target=target, icon=icon)


def reveal(title: str, target: str, icon: str = "") -> Action:
    return Action(title=title, do="reveal", target=target, icon=icon)


def copy_text(title: str, target: str, icon: str = "") -> Action:
    return Action(title=title, do="copy", target=target, icon=icon)


def paste_text(title: str, target: str, icon: str = "") -> Action:
    return Action(title=title, do="paste", target=target, icon=icon)


def run_action(title: str, target: str = "", icon: str = "") -> Action:
    return Action(title=title, do="run", target=target, icon=icon)


def push_view(title: str, target: str = "", icon: str = "") -> Action:
    return Action(title=title, do="push", target=target, icon=icon)


@dataclass
class Item:
    id: str
    title: str
    subtitle: str = ""
    icon: str = ""
    accessory: str = ""
    markdown: str = ""
    actions: list[Action] = field(default_factory=list)

    def to_dict(self) -> dict:
        out: dict = {"id": self.id, "title": self.title}
        if self.subtitle:
            out["subtitle"] = self.subtitle
        if self.icon:
            out["icon"] = self.icon
        if self.accessory:
            out["accessory"] = self.accessory
        if self.markdown:
            out["markdown"] = self.markdown
        if self.actions:
            out["actions"] = [a.to_dict() for a in self.actions]
        return out


def _attach_storage(
    out: dict,
    storage_set: dict[str, str] | list[tuple[str, str]] | None,
    storage_del: list[str] | None,
) -> dict:
    if storage_set:
        pairs = list(storage_set.items()) if isinstance(storage_set, dict) else list(storage_set)
        out["storage_set"] = [{"key": str(k), "value": str(v)} for k, v in pairs]
    if storage_del:
        out["storage_del"] = [str(k) for k in storage_del]
    return out


@dataclass
class Choice:
    title: str
    value: str

    def to_dict(self) -> dict:
        return {"title": self.title, "value": self.value}


@dataclass
class FormField:
    name: str
    title: str
    kind: str = "text"
    value: str = ""
    placeholder: str = ""
    required: bool = False
    options: list[Choice] = field(default_factory=list)

    def to_dict(self) -> dict:
        out: dict = {
            "name": self.name,
            "title": self.title,
            "type": self.kind,
            "value": self.value,
            "placeholder": self.placeholder,
            "required": self.required,
        }
        if self.options:
            out["options"] = [opt.to_dict() for opt in self.options]
        return out


@dataclass
class ListView:
    items: list[Item] = field(default_factory=list)
    title: str = ""
    placeholder: str = ""
    empty: str = ""
    live: bool = False
    storage_set: dict[str, str] | list[tuple[str, str]] | None = None
    storage_del: list[str] | None = None

    def to_dict(self) -> dict:
        return _attach_storage(
            {
                "view": "list",
                "title": self.title,
                "placeholder": self.placeholder,
                "empty": self.empty,
                "live": self.live,
                "items": [item.to_dict() for item in self.items],
            },
            self.storage_set,
            self.storage_del,
        )


@dataclass
class GridView:
    items: list[Item] = field(default_factory=list)
    title: str = ""
    placeholder: str = ""
    empty: str = ""
    columns: int = 3
    live: bool = False
    storage_set: dict[str, str] | list[tuple[str, str]] | None = None
    storage_del: list[str] | None = None

    def to_dict(self) -> dict:
        return _attach_storage(
            {
                "view": "grid",
                "title": self.title,
                "placeholder": self.placeholder,
                "empty": self.empty,
                "columns": max(2, min(4, int(self.columns))),
                "live": self.live,
                "items": [item.to_dict() for item in self.items],
            },
            self.storage_set,
            self.storage_del,
        )


@dataclass
class DetailView:
    markdown: str
    title: str = ""
    actions: list[Action] = field(default_factory=list)
    storage_set: dict[str, str] | list[tuple[str, str]] | None = None
    storage_del: list[str] | None = None

    def to_dict(self) -> dict:
        return _attach_storage(
            {
                "view": "detail",
                "title": self.title,
                "markdown": self.markdown,
                "actions": [a.to_dict() for a in self.actions],
            },
            self.storage_set,
            self.storage_del,
        )


@dataclass
class FormView:
    fields: list[FormField]
    title: str = ""
    submit_title: str = "Submit"
    # Comes back with what was filled in. The process that made the form may have ended meanwhile, so do not keep in memory which form it was.
    form: str = ""
    storage_set: dict[str, str] | list[tuple[str, str]] | None = None
    storage_del: list[str] | None = None

    def to_dict(self) -> dict:
        return _attach_storage(
            {
                "view": "form",
                "title": self.title,
                "submit_title": self.submit_title,
                "fields": [f.to_dict() for f in self.fields],
                **({"form": self.form} if self.form else {}),
            },
            self.storage_set,
            self.storage_del,
        )


@dataclass
class ActionResult:
    message: str = ""
    close: bool = False
    refresh: bool = False
    storage_set: dict[str, str] | list[tuple[str, str]] | None = None
    storage_del: list[str] | None = None

    def to_dict(self) -> dict:
        return _attach_storage(
            {"message": self.message, "close": self.close, "refresh": self.refresh},
            self.storage_set,
            self.storage_del,
        )


@dataclass
class MenuLine:
    """A line in Vein's menu: `open` an https address, `run` a command of this extension, or only words."""

    title: str
    kind: str = ""
    target: str = ""

    def to_dict(self) -> dict:
        return {"title": self.title, "do": self.kind, "target": self.target} if self.kind else {"title": self.title}


@dataclass
class BackgroundResult:
    """The answer of a command that ran by itself. Without `menu` the lines of the last time stay."""

    message: str = ""
    menu_text: str = ""
    menu: list[MenuLine] | None = None
    storage_set: dict[str, str] | list[tuple[str, str]] | None = None
    storage_del: list[str] | None = None

    def to_dict(self) -> dict:
        out: dict = {"message": self.message}
        if self.menu is not None or self.menu_text:
            out["menu"] = {"text": self.menu_text, "items": [line.to_dict() for line in self.menu or []]}
        return _attach_storage(out, self.storage_set, self.storage_del)


@dataclass
class ActionContext:
    command: str
    item_id: str
    title: str
    target: str


@dataclass
class SubmitContext:
    command: str
    values: dict[str, str]
    form: str = ""


Reply = ListView | GridView | DetailView | FormView | ActionResult | BackgroundResult | dict | None


def _serialize_reply(value: Reply) -> dict:
    if value is None:
        return ActionResult().to_dict()
    if isinstance(value, dict):
        return value
    return value.to_dict()


class App:
    """Routes Vein JSON-RPC requests (`open`, `query`, `action`, `submit`, `background`, `close`) to decorated handlers."""

    def __init__(self) -> None:
        self._commands: dict[str, Callable[[], Reply]] = {}
        self._queries: dict[str, Callable[[str], Reply]] = {}
        self._actions: dict[str, Callable[[ActionContext], Reply]] = {}
        self._default_action: Callable[[ActionContext], Reply] | None = None
        self._submits: dict[str, Callable[[SubmitContext], Reply]] = {}
        self._default_submit: Callable[[SubmitContext], Reply] | None = None
        self._backgrounds: dict[str, Callable[[], Reply]] = {}
        self._close_handler: Callable[[str], None] | None = None
        self.prefs: dict[str, str] = {}
        self.storage: dict[str, str] = {}
        # Tokens of the services in `sign_in` that the user signed in to, by name. Never log or save them.
        self.tokens: dict[str, str] = {}

    def command(self, name: str) -> Callable[[Callable[[], Reply]], Callable[[], Reply]]:
        def register(fn: Callable[[], Reply]) -> Callable[[], Reply]:
            self._commands[name] = fn
            return fn

        return register

    def query(self, command: str) -> Callable[[Callable[[str], Reply]], Callable[[str], Reply]]:
        def register(fn: Callable[[str], Reply]) -> Callable[[str], Reply]:
            self._queries[command] = fn
            return fn

        return register

    def action(
        self, command: str | None = None
    ) -> Callable[[Callable[[ActionContext], Reply]], Callable[[ActionContext], Reply]]:
        def register(fn: Callable[[ActionContext], Reply]) -> Callable[[ActionContext], Reply]:
            if command is None:
                self._default_action = fn
            else:
                self._actions[command] = fn
            return fn

        return register

    def submit(
        self, command: str | None = None
    ) -> Callable[[Callable[[SubmitContext], Reply]], Callable[[SubmitContext], Reply]]:
        def register(fn: Callable[[SubmitContext], Reply]) -> Callable[[SubmitContext], Reply]:
            if command is None:
                self._default_submit = fn
            else:
                self._submits[command] = fn
            return fn

        return register

    def background(self, command: str) -> Callable[[Callable[[], Reply]], Callable[[], Reply]]:
        def register(fn: Callable[[], Reply]) -> Callable[[], Reply]:
            self._backgrounds[command] = fn
            return fn

        return register

    def on_close(self, fn: Callable[[str], None]) -> Callable[[str], None]:
        self._close_handler = fn
        return fn

    def _sync_env_kv(self, params: dict) -> None:
        def told(name: str) -> dict[str, str]:
            # Left out means empty, for example after the last entry was deleted.
            raw = params.get(name)
            return {str(k): str(v) for k, v in raw.items()} if isinstance(raw, dict) else {}

        self.prefs, self.storage, self.tokens = told("prefs"), told("storage"), told("tokens")

    def handle_request(self, req: dict) -> dict | None:
        method = str(req.get("method", ""))
        params = req.get("params") or {}
        if not isinstance(params, dict):
            raise ValueError("Request params must be an object")
        cmd = str(params.get("command", ""))
        if method == "close":
            if self._close_handler is not None:
                self._close_handler(cmd)
            return None
        if method == "open":
            self._sync_env_kv(params)
            handler = self._commands.get(cmd)
            if handler is None:
                raise KeyError(f"Unknown command: {cmd}")
            return _serialize_reply(handler())
        if method == "background":
            self._sync_env_kv(params)
            b_handler = self._backgrounds.get(cmd)
            if b_handler is None:
                raise KeyError(f"Nothing runs in the background for: {cmd}")
            return _serialize_reply(b_handler())
        if method == "query":
            text = str(params.get("text", ""))
            q_handler = self._queries.get(cmd)
            if q_handler is not None:
                return _serialize_reply(q_handler(text))
            c_handler = self._commands.get(cmd)
            if c_handler is not None:
                return _serialize_reply(c_handler())
            raise KeyError(f"Unknown command: {cmd}")
        if method == "action":
            ctx = ActionContext(
                command=cmd,
                item_id=str(params.get("id", "")),
                title=str(params.get("action", "")),
                target=str(params.get("target", "")),
            )
            a_handler = self._actions.get(cmd) or self._default_action
            if a_handler is None:
                return ActionResult(message="Done").to_dict()
            return _serialize_reply(a_handler(ctx))
        if method == "submit":
            raw_vals = params.get("values")
            vals = {str(k): str(v) for k, v in raw_vals.items()} if isinstance(raw_vals, dict) else {}
            ctx = SubmitContext(command=cmd, values=vals, form=str(params.get("form", "")))
            s_handler = self._submits.get(cmd) or self._default_submit
            if s_handler is None:
                return ActionResult(message="Submitted").to_dict()
            return _serialize_reply(s_handler(ctx))
        raise ValueError(f"Unknown method: {method}")

    def handle_line(self, line: str, stderr: TextIO | None = None) -> str | None:
        stripped = line.strip()
        if not stripped:
            return None
        req_id = None
        try:
            req = json.loads(stripped)
            if not isinstance(req, dict):
                raise ValueError("Request must be a JSON object")
            req_id = req.get("id")
            result = self.handle_request(req)
            if req_id is None or result is None:
                return None
            return json.dumps({"jsonrpc": "2.0", "id": req_id, "result": result}, ensure_ascii=False)
        except Exception as exc:
            log(f"vein_ext error: {exc}", stderr=stderr)
            if req_id is None:
                return None
            return json.dumps(
                {"jsonrpc": "2.0", "id": req_id, "error": {"code": -1, "message": str(exc)}},
                ensure_ascii=False,
            )

    def serve(
        self,
        stdin: TextIO | None = None,
        stdout: TextIO | None = None,
        stderr: TextIO | None = None,
    ) -> None:
        inp = stdin if stdin is not None else sys.stdin
        out = stdout if stdout is not None else sys.stdout
        err = stderr if stderr is not None else sys.stderr
        if stdin is None and hasattr(inp, "reconfigure"):
            inp.reconfigure(encoding="utf-8")
        if stdout is None and hasattr(out, "reconfigure"):
            # A file name on Linux can hold letters that are no UTF-8.
            out.reconfigure(encoding="utf-8", errors="replace")
        for line in inp:
            reply = self.handle_line(line, stderr=err)
            if reply is not None:
                out.write(reply + "\n")
                out.flush()
