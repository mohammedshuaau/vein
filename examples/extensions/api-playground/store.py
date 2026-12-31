"""Bounded, cross-platform persistence and data model for API Playground.

Stores saved endpoints in `VEIN_DATA/endpoints.json` atomically (`0600` on POSIX),
preserving unreadable files before replacing them (Vein Rule V6). Also produces compact
summary pairs for Vein's built-in `kv.json` local storage (`EXT-19`).
"""
from __future__ import annotations

from dataclasses import dataclass, field
import json
import os
from pathlib import Path
import re
import time

MAX_ENDPOINTS = 50
MAX_FIELD_LEN = 2048
MAX_BODY_LEN = 32_768
# More than everything together can take, so that what was saved can be read again.
MAX_FILE_LEN = 16_000_000
PARAM_RE = re.compile(r"\{([A-Za-z0-9_-]{1,32})\}")


@dataclass
class Endpoint:
    id: str
    name: str
    project: str
    method: str
    url: str
    headers: str = ""
    body: str = ""
    last_status: int = 0
    last_ms: int = 0
    tags: list[str] = field(default_factory=list)

    def to_dict(self) -> dict:
        return {
            "id": self.id,
            "name": self.name,
            "project": self.project,
            "method": self.method,
            "url": self.url,
            "headers": self.headers,
            "body": self.body,
            "last_status": self.last_status,
            "last_ms": self.last_ms,
            "tags": self.tags,
        }

    @classmethod
    def from_dict(cls, raw: dict) -> Endpoint | None:
        if not isinstance(raw, dict):
            return None
        eid = str(raw.get("id", "")).strip()[:64]
        name = str(raw.get("name", "")).strip()[:120]
        url = str(raw.get("url", "")).strip()[:MAX_FIELD_LEN]
        if not eid or not name or not url:
            return None
        project = str(raw.get("project", "General")).strip()[:64] or "General"
        method = str(raw.get("method", "GET")).strip().upper()[:12] or "GET"
        headers = str(raw.get("headers", ""))[:4096]
        body = str(raw.get("body", ""))[:MAX_BODY_LEN]
        try:
            last_status = max(0, min(999, int(raw.get("last_status", 0))))
        except (TypeError, ValueError):
            last_status = 0
        try:
            last_ms = max(0, min(600_000, int(raw.get("last_ms", 0))))
        except (TypeError, ValueError):
            last_ms = 0
        raw_tags = raw.get("tags")
        tags = [str(t).strip()[:32] for t in raw_tags[:8] if str(t).strip()] if isinstance(raw_tags, list) else []
        return cls(
            id=eid,
            name=name,
            project=project,
            method=method,
            url=url,
            headers=headers,
            body=body,
            last_status=last_status,
            last_ms=last_ms,
            tags=tags,
        )


def starter_endpoints() -> list[Endpoint]:
    """Read-only starter examples. Nothing runs until the user explicitly sends a request."""
    return [
        Endpoint(
            id="httpbin-get",
            name="HTTPBin Echo GET",
            project="Demo",
            method="GET",
            url="https://httpbin.org/get",
            headers="Accept: application/json",
            tags=["demo", "get"],
        ),
        Endpoint(
            id="github-repo",
            name="GitHub Repository Info",
            project="GitHub",
            method="GET",
            url="https://api.github.com/repos/{owner}/{repo}",
            headers="Accept: application/vnd.github+json",
            tags=["github", "template", "params"],
        ),
        Endpoint(
            id="httpbin-post",
            name="HTTPBin JSON Echo POST",
            project="Demo",
            method="POST",
            url="https://httpbin.org/post",
            headers="Content-Type: application/json",
            body='{"hello": "vein"}',
            tags=["demo", "post", "json"],
        ),
    ]


def extract_url_params(url_template: str) -> list[str]:
    """Returns unique `{param}` names in order of appearance (max 4 to fit every skin's form height)."""
    seen: list[str] = []
    for match in PARAM_RE.finditer(url_template):
        key = match.group(1)
        if key not in seen:
            seen.append(key)
        if len(seen) >= 4:
            break
    return seen


def split_project_and_name(raw_label: str) -> tuple[str, str]:
    """Parses `Project / Endpoint Name` into `(project, name)`, defaulting project to `General`."""
    cleaned = raw_label.strip()
    if "/" in cleaned:
        proj, rest = cleaned.split("/", 1)
        proj = proj.strip()[:64]
        rest = rest.strip()[:120]
        if proj and rest:
            return (proj, rest)
    return ("General", cleaned[:120])


def make_id(name: str, existing: list[Endpoint]) -> str:
    slug = re.sub(r"[^a-z0-9]+", "-", name.lower()).strip("-")[:32] or "endpoint"
    taken = {ep.id for ep in existing}
    if slug not in taken:
        return slug
    suffix = int(time.time() * 1000) % 100_000
    while f"{slug}-{suffix}" in taken:
        suffix += 1
    return f"{slug}-{suffix}"


def _write_private_atomic(target: Path, content: str) -> None:
    target.parent.mkdir(parents=True, exist_ok=True)
    tmp = target.with_name(f".{target.name}.{os.getpid()}.{time.time_ns()}.tmp")
    data = content.encode("utf-8")
    if os.name == "posix":
        fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
        try:
            with os.fdopen(fd, "wb") as fh:
                fh.write(data)
            os.replace(tmp, target)
        except Exception:
            try:
                tmp.unlink(missing_ok=True)
            except OSError:
                pass
            raise
    else:
        try:
            tmp.write_bytes(data)
            os.replace(tmp, target)
        except Exception:
            try:
                tmp.unlink(missing_ok=True)
            except OSError:
                pass
            raise


class EndpointStore:
    """Manages saved API endpoints inside a private folder with safe recovery."""

    def __init__(self, folder: Path) -> None:
        self.folder = folder
        self.path = folder / "endpoints.json"

    def load(self) -> list[Endpoint]:
        if not self.path.exists():
            return starter_endpoints()
        try:
            with open(self.path, "rb") as fh:
                raw_bytes = fh.read(MAX_FILE_LEN + 1)
            if len(raw_bytes) > MAX_FILE_LEN:
                raise ValueError("endpoints.json is too large")
            decoded = json.loads(raw_bytes.decode("utf-8"))
            if not isinstance(decoded, list):
                raise ValueError("endpoints.json must contain a JSON array")
            items: list[Endpoint] = []
            for entry in decoded:
                ep = Endpoint.from_dict(entry)
                if ep is not None:
                    items.append(ep)
                if len(items) >= MAX_ENDPOINTS:
                    break
            return items
        except Exception:
            # Preserve unreadable file before replacing (Vein Rule V6).
            backup = self.folder / f"endpoints.corrupt.{int(time.time())}.json"
            try:
                if not backup.exists():
                    os.replace(self.path, backup)
            except OSError:
                pass
            return starter_endpoints()

    def save(self, endpoints: list[Endpoint]) -> None:
        capped = endpoints[:MAX_ENDPOINTS]
        payload = json.dumps([ep.to_dict() for ep in capped], indent=2, ensure_ascii=False)
        _write_private_atomic(self.path, payload)


def summary_kv(endpoints: list[Endpoint], last_name: str = "", last_status: str = "") -> dict[str, str]:
    """Compact key-value updates synced into Vein's managed `kv.json` (`EXT-19`)."""
    out = {"endpoint_count": str(len(endpoints))}
    if last_name:
        out["last_endpoint"] = last_name[:120]
    if last_status:
        out["last_status"] = last_status[:32]
    return out
