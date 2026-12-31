#!/usr/bin/env python3
"""API Playground: saved REST & GraphQL request runner built with the Vein Python kit.

Demonstrates Vein's full interactive extension protocol across macOS, Windows and Linux:
- Live-filtered List views grouped by project
- Multi-field Form views with method dropdowns and `{param}` template prompts
- Formatted Markdown Detail views with latency, headers and pretty JSON
- Extension Preferences (`timeout_s`, `default_base_url`, `allow_localhost`)
- Both Vein's managed `kv.json` (`storage_set`) and `VEIN_DATA/endpoints.json`
- Explicit confirmation before destructive deletes and SSRF-safe direct HTTP/HTTPS
"""
from __future__ import annotations

from dataclasses import dataclass
import json
from typing import Callable

import http_client
import store
import vein_ext

METHOD_ICON = {
    "GET": "🟢",
    "POST": "🟡",
    "PUT": "🔵",
    "PATCH": "🟠",
    "DELETE": "🔴",
    "HEAD": "⚪",
    "OPTIONS": "🟣",
}

METHOD_CHOICES = [vein_ext.Choice(m, m) for m in http_client.ALLOWED_METHODS]
CURL_MODE_CHOICES = [
    vein_ext.Choice("Run immediately", "run"),
    vein_ext.Choice("Save & Run", "save_run"),
    vein_ext.Choice("Save to Endpoints", "save"),
]


@dataclass
class _FormMode:
    """What a form was for. It goes along with the form, because this process may have ended before it is sent."""

    kind: str = "new"  # "new" | "edit" | "quick" | "params" | "custom_run" | "curl"
    endpoint_id: str = ""

    def __str__(self) -> str:
        return f"{self.kind}:{self.endpoint_id}"

    @classmethod
    def of(cls, form: str) -> _FormMode:
        kind, _, endpoint_id = form.partition(":")
        return cls(kind, endpoint_id)


# A target may hold 64 KB.
RERUN_MAX = 60_000


def create_app(
    data_folder_fn: Callable[[], store.Path] | None = None,
    resolver: http_client.Resolver | None = None,
) -> vein_ext.App:
    """Creates a self-contained App instance (dependency-injectable for unit tests)."""
    app = vein_ext.App()
    last_query = ""

    def get_store() -> store.EndpointStore:
        folder = data_folder_fn() if data_folder_fn is not None else vein_ext.data_dir()
        return store.EndpointStore(folder)

    def pref_timeout() -> float:
        return http_client.clamp_timeout(app.prefs.get("timeout_s"))

    def pref_base_url() -> str:
        return app.prefs.get("default_base_url", "").strip()

    def pref_allow_localhost() -> bool:
        return http_client.is_truthy(app.prefs.get("allow_localhost", "no"))

    def find_endpoint(endpoints: list[store.Endpoint], eid: str) -> store.Endpoint | None:
        return next((ep for ep in endpoints if ep.id == eid), None)

    def build_endpoints_list(query: str, storage_updates: dict[str, str] | None = None) -> vein_ext.ListView:
        nonlocal last_query
        last_query = query
        endpoints = get_store().load()
        endpoints.sort(key=lambda ep: (ep.project.lower(), ep.name.lower()))
        q = query.strip().lower()

        items: list[vein_ext.Item] = []
        for ep in endpoints:
            haystack = f"{ep.name} {ep.project} {ep.method} {ep.url} {' '.join(ep.tags)}".lower()
            if q and q not in haystack:
                continue
            params = store.extract_url_params(ep.url)
            icon = METHOD_ICON.get(ep.method, "🔌")
            accessory = (
                f"{ep.last_status} · {ep.last_ms} ms"
                if ep.last_status > 0
                else (f"{len(params)} params" if params else ep.method)
            )
            curl_cmd = http_client.to_curl(ep.method, ep.url, ep.headers, ep.body)
            primary_label = "Fill Params & Send" if params else "Send Request"
            actions = [
                vein_ext.push_view(primary_label, f"send:{ep.id}"),
                vein_ext.push_view("Customize & Send", f"custom:{ep.id}"),
                vein_ext.copy_text("Copy as curl", curl_cmd),
                vein_ext.run_action("Edit Endpoint", f"edit:{ep.id}"),
                vein_ext.run_action("Duplicate Endpoint", f"dup:{ep.id}"),
                vein_ext.copy_text("Copy Deep Link", "vein://ext/api-playground/endpoints"),
                vein_ext.run_action("Delete Endpoint", f"askdel:{ep.id}"),
            ]
            items.append(
                vein_ext.Item(
                    id=ep.id,
                    title=f"[{ep.project}] {ep.name}",
                    subtitle=f"{ep.method} {ep.url}",
                    icon=icon,
                    accessory=accessory,
                    actions=actions,
                )
            )

        if not q or "new" in q or "add" in q or "create" in q:
            items.append(
                vein_ext.Item(
                    id="__new__",
                    title="New Saved Endpoint",
                    subtitle="Save a reusable REST or GraphQL request",
                    icon="➕",
                    accessory="Form",
                    actions=[vein_ext.run_action("Create Endpoint", "open:new")],
                )
            )
        if not q or "quick" in q or "request" in q or "curl" in q:
            items.append(
                vein_ext.Item(
                    id="__quick__",
                    title="Quick One-Off Request",
                    subtitle="Send an HTTP/HTTPS request without saving it",
                    icon="⚡",
                    accessory="Form",
                    actions=[vein_ext.push_view("Open Quick Request", "open:quick")],
                )
            )
        if not q or "curl" in q or "paste" in q or "import" in q:
            items.append(
                vein_ext.Item(
                    id="__curl__",
                    title="Import / Run from curl",
                    subtitle="Paste any curl command to run or save as an endpoint",
                    icon="📋",
                    accessory="Form",
                    actions=[vein_ext.push_view("Paste curl Command", "open:curl")],
                )
            )

        kv = storage_updates if storage_updates is not None else store.summary_kv(endpoints)
        return vein_ext.ListView(
            title="API Playground",
            placeholder="Filter saved endpoints by project, method, URL or tag",
            empty="No matching endpoints. Press Escape to clear search or add a new endpoint.",
            live=True,
            items=items,
            storage_set=kv,
        )

    def build_endpoint_form(ep: store.Endpoint | None) -> vein_ext.FormView:
        editing = ep is not None
        label_val = f"{ep.project} / {ep.name}" if ep else ""
        # Kept to 5 fields (~334 px) so every field fits cleanly in Liquid, Classic and Terminal skins.
        return vein_ext.FormView(
            title=f"Edit: {ep.name}" if ep else "New Saved Endpoint",
            submit_title="Save Changes" if editing else "Save Endpoint",
            form=str(_FormMode("edit" if editing else "new", ep.id if ep else "")),
            fields=[
                vein_ext.FormField(
                    name="name",
                    title="Project / Name",
                    value=label_val,
                    placeholder="e.g. Payments / Health Check",
                    required=True,
                ),
                vein_ext.FormField(
                    name="method",
                    title="Method",
                    kind="dropdown",
                    value=ep.method if ep else "GET",
                    options=METHOD_CHOICES,
                ),
                vein_ext.FormField(
                    name="url",
                    title="URL (supports {param} placeholders)",
                    value=ep.url if ep else "",
                    placeholder="https://api.example.com/v1/items/{id}",
                    required=True,
                ),
                vein_ext.FormField(
                    name="headers",
                    title="Headers (Key: Value; Key2: Value2 — avoid secrets)",
                    value=ep.headers if ep else "",
                    placeholder="Accept: application/json",
                ),
                vein_ext.FormField(
                    name="body",
                    title="Payload (for POST/PUT/PATCH/DELETE)",
                    value=ep.body if ep else "",
                    placeholder='{"key": "value"}',
                ),
            ],
        )

    def build_quick_form(prefill: store.Endpoint | None = None) -> vein_ext.FormView:
        return vein_ext.FormView(
            title=f"Customize & Send: {prefill.name}" if prefill else "Quick API Request",
            submit_title="Send Request",
            form=str(_FormMode("custom_run" if prefill else "quick", prefill.id if prefill else "")),
            fields=[
                vein_ext.FormField(
                    name="method",
                    title="Method",
                    kind="dropdown",
                    value=prefill.method if prefill else "GET",
                    options=METHOD_CHOICES,
                ),
                vein_ext.FormField(
                    name="url",
                    title="URL (or paste a full curl command)",
                    value=prefill.url if prefill else "",
                    placeholder="https://httpbin.org/get  or  curl -X GET https://...",
                    required=True,
                ),
                vein_ext.FormField(
                    name="headers",
                    title="Headers (Key: Value; Key2: Value2)",
                    value=prefill.headers if prefill else "",
                    placeholder="Accept: application/json",
                ),
                vein_ext.FormField(
                    name="body",
                    title="Payload (for POST/PUT/PATCH/DELETE)",
                    value=prefill.body if prefill else "",
                    placeholder='{"hello": "vein"}',
                ),
            ],
        )

    def build_params_form(ep: store.Endpoint, param_names: list[str]) -> vein_ext.FormView:
        fields = [
            vein_ext.FormField(
                name=f"p_{p}",
                title=f"Path parameter: {{{p}}}",
                placeholder=f"Value for {p}",
                required=True,
            )
            for p in param_names
        ]
        if ep.method in ("POST", "PUT", "PATCH", "DELETE"):
            fields.append(
                vein_ext.FormField(
                    name="body",
                    title="Request Payload",
                    value=ep.body,
                    placeholder='{"key": "value"}',
                )
            )
        return vein_ext.FormView(
            title=f"Send: {ep.name}",
            submit_title="Send Request",
            form=str(_FormMode("params", ep.id)),
            fields=fields,
        )

    def build_curl_form() -> vein_ext.FormView:
        return vein_ext.FormView(
            title="Import / Run from curl",
            submit_title="Run / Import",
            form=str(_FormMode("curl")),
            fields=[
                vein_ext.FormField(
                    name="curl",
                    title="curl command",
                    placeholder='curl -H "Accept: application/json" https://api.github.com/zen',
                    required=True,
                ),
                vein_ext.FormField(
                    name="mode",
                    title="Action",
                    kind="dropdown",
                    value="run",
                    options=CURL_MODE_CHOICES,
                ),
                vein_ext.FormField(
                    name="name",
                    title="Project / Name (optional, used when saving)",
                    placeholder="e.g. Demo / GitHub Zen",
                ),
            ],
        )

    def execute_and_render(
        *,
        name: str,
        method: str,
        url: str,
        headers: str,
        body: str,
        endpoint_id: str = "",
    ) -> vein_ext.DetailView:
        resp = http_client.send_request(
            method=method,
            url=url,
            headers_text=headers,
            body_text=body,
            timeout_s=pref_timeout(),
            base_url=pref_base_url(),
            allow_localhost=pref_allow_localhost(),
            resolver=resolver,
        )
        endpoints = get_store().load()
        if endpoint_id:
            for ep in endpoints:
                if ep.id == endpoint_id:
                    ep.last_status = resp.status
                    ep.last_ms = resp.elapsed_ms
                    get_store().save(endpoints)
                    break

        md, copy_body = http_client.format_response_markdown(name, resp, request_payload=body)
        curl_cmd = http_client.to_curl(method, url, headers, body)
        rerun = "rerun:" + json.dumps([name, method, url, headers, body, endpoint_id])

        actions: list[vein_ext.Action] = []
        if copy_body:
            actions.append(vein_ext.copy_text("Copy Response", copy_body))
        actions.append(vein_ext.copy_text("Copy as curl", curl_cmd))
        if len(rerun) <= RERUN_MAX:
            actions.append(vein_ext.run_action("Re-run Request", rerun))

        kv = store.summary_kv(endpoints, last_name=name, last_status=f"{resp.status} ({resp.elapsed_ms} ms)")
        return vein_ext.DetailView(
            title=f"{resp.status} · {name}",
            markdown=md,
            actions=actions,
            storage_set=kv,
        )

    @app.command("endpoints")
    def open_endpoints() -> vein_ext.ListView:
        return build_endpoints_list("")

    @app.query("endpoints")
    def query_endpoints(text: str) -> vein_ext.ListView:
        return build_endpoints_list(text)

    @app.command("new")
    def open_new() -> vein_ext.FormView:
        nonlocal last_query
        last_query = ""
        return build_endpoint_form(None)

    @app.command("quick")
    def open_quick() -> vein_ext.FormView:
        return build_quick_form(None)

    @app.command("curl")
    def open_curl() -> vein_ext.FormView:
        return build_curl_form()

    @app.action()
    def on_action(ctx: vein_ext.ActionContext) -> vein_ext.Reply:
        target = ctx.target.strip()
        if target == "open:new":
            return build_endpoint_form(None)
        if target == "open:quick":
            return build_quick_form(None)
        if target == "open:curl":
            return build_curl_form()

        endpoints = get_store().load()

        if target.startswith("rerun:"):
            name, method, url, headers, body, eid = json.loads(target[6:])
            return execute_and_render(name=name, method=method, url=url, headers=headers, body=body, endpoint_id=eid)

        if target.startswith("send:"):
            eid = target[5:]
            ep = find_endpoint(endpoints, eid)
            if ep is None:
                return vein_ext.ActionResult(message="Endpoint not found.")
            params = store.extract_url_params(ep.url)
            if params:
                return build_params_form(ep, params)
            return execute_and_render(
                name=ep.name,
                method=ep.method,
                url=ep.url,
                headers=ep.headers,
                body=ep.body,
                endpoint_id=ep.id,
            )

        if target.startswith("custom:"):
            eid = target[7:]
            ep = find_endpoint(endpoints, eid)
            if ep is None:
                return vein_ext.ActionResult(message="Endpoint not found.")
            return build_quick_form(ep)

        if target.startswith("edit:"):
            eid = target[5:]
            ep = find_endpoint(endpoints, eid)
            if ep is None:
                return vein_ext.ActionResult(message="Endpoint not found.")
            return build_endpoint_form(ep)

        if target.startswith("dup:"):
            eid = target[4:]
            ep = find_endpoint(endpoints, eid)
            if ep is None:
                return vein_ext.ActionResult(message="Endpoint not found.")
            if len(endpoints) >= store.MAX_ENDPOINTS:
                return vein_ext.ActionResult(message=f"Endpoint limit reached ({store.MAX_ENDPOINTS}).")
            copy_name = f"{ep.name} (Copy)"[:120]
            clone = store.Endpoint(
                id=store.make_id(copy_name, endpoints),
                name=copy_name,
                project=ep.project,
                method=ep.method,
                url=ep.url,
                headers=ep.headers,
                body=ep.body,
                tags=list(ep.tags),
            )
            endpoints.append(clone)
            get_store().save(endpoints)
            return build_endpoints_list(last_query, store.summary_kv(endpoints))

        if target.startswith("askdel:"):
            eid = target[7:]
            ep = find_endpoint(endpoints, eid)
            if ep is None:
                return vein_ext.ActionResult(message="Endpoint not found.")
            return vein_ext.DetailView(
                title=f"Delete {ep.name}?",
                markdown=(
                    f"# Delete `{ep.name}`?\n\n"
                    f"This will permanently remove **{ep.method} {ep.url}** from project **{ep.project}**.\n\n"
                    "- Press **Return** to confirm deletion.\n"
                    "- Press **Escape** to keep it."
                ),
                actions=[
                    vein_ext.run_action(f"Delete {ep.name}", f"confirmdel:{ep.id}"),
                    vein_ext.run_action("Cancel", "cancel:list"),
                ],
            )

        if target.startswith("confirmdel:"):
            eid = target[11:]
            kept = [ep for ep in endpoints if ep.id != eid]
            if len(kept) == len(endpoints):
                return build_endpoints_list(last_query)
            get_store().save(kept)
            return build_endpoints_list(last_query, store.summary_kv(kept))

        if target == "cancel:list":
            return build_endpoints_list(last_query)

        raise ValueError(f"Unknown action target: {target}")

    @app.submit()
    def on_submit(ctx: vein_ext.SubmitContext) -> vein_ext.Reply:
        vals = ctx.values
        mode = _FormMode.of(ctx.form)

        if mode.kind == "curl":
            parsed = http_client.parse_curl(vals.get("curl", ""))
            action_mode = vals.get("mode", "run").strip() or "run"
            raw_name = vals.get("name", "").strip()
            default_label = f"{parsed.method} {parsed.url.split('://', 1)[-1][:42]}"
            project, name = store.split_project_and_name(raw_name) if raw_name else ("Imported", default_label)
            saved_id = ""
            if action_mode in ("save", "save_run"):
                probe_url = store.PARAM_RE.sub("sample", parsed.url)
                full_probe = http_client.resolve_relative_url(probe_url, pref_base_url())
                http_client.validate_url(full_probe, allow_localhost=True, resolver=lambda _h, _p: ["93.184.216.34"])
                st = get_store()
                endpoints = st.load()
                if len(endpoints) >= store.MAX_ENDPOINTS:
                    raise http_client.RequestValidationError(f"Endpoint limit reached ({store.MAX_ENDPOINTS}).")
                saved_id = store.make_id(name, endpoints)
                endpoints.append(
                    store.Endpoint(
                        id=saved_id,
                        name=name,
                        project=project,
                        method=parsed.method,
                        url=parsed.url,
                        headers=parsed.headers_text.replace("\n", "; "),
                        body=parsed.body_text,
                        tags=["curl"],
                    )
                )
                st.save(endpoints)
                if action_mode == "save":
                    return build_endpoints_list("", store.summary_kv(endpoints, last_name=name))
            return execute_and_render(
                name=name if raw_name else default_label,
                method=parsed.method,
                url=parsed.url,
                headers=parsed.headers_text,
                body=parsed.body_text,
                endpoint_id=saved_id,
            )

        if mode.kind in ("quick", "custom_run"):
            url = vals.get("url", "").strip()
            method = http_client.normalize_method(vals.get("method", "GET"))
            headers = vals.get("headers", "").strip()
            body = vals.get("body", "")
            if http_client.looks_like_curl(url):
                parsed = http_client.parse_curl(url)
                url = parsed.url
                method = parsed.method
                if not headers:
                    headers = parsed.headers_text
                if not body:
                    body = parsed.body_text
            label = url[:48] or "Quick Request"
            if mode.endpoint_id:
                ep = find_endpoint(get_store().load(), mode.endpoint_id)
                if ep is not None:
                    label = ep.name
            return execute_and_render(
                name=label,
                method=method,
                url=url,
                headers=headers,
                body=body,
                endpoint_id=mode.endpoint_id,
            )

        if mode.kind == "params":
            ep = find_endpoint(get_store().load(), mode.endpoint_id)
            if ep is None:
                raise ValueError("Endpoint no longer exists.")
            param_values = {name: vals.get(f"p_{name}", "") for name in store.extract_url_params(ep.url)}
            resolved_url = http_client.substitute_url_params(ep.url, param_values)
            body = vals.get("body", ep.body)
            return execute_and_render(
                name=ep.name,
                method=ep.method,
                url=resolved_url,
                headers=ep.headers,
                body=body,
                endpoint_id=ep.id,
            )

        # Save new or edited endpoint.
        raw_name = vals.get("name", "").strip()
        explicit_project = vals.get("project", "").strip()[:64]
        if explicit_project:
            project, name = explicit_project, raw_name[:120]
        else:
            project, name = store.split_project_and_name(raw_name)
        method = http_client.normalize_method(vals.get("method", "GET"))
        url = vals.get("url", "").strip()
        headers = vals.get("headers", "").strip()
        body = vals.get("body", "")
        if http_client.looks_like_curl(url):
            parsed = http_client.parse_curl(url)
            url = parsed.url
            method = parsed.method
            if not headers:
                headers = parsed.headers_text.replace("\n", "; ")
            if not body:
                body = parsed.body_text

        if not name:
            raise http_client.RequestValidationError("Endpoint name is required.")
        if not url:
            raise http_client.RequestValidationError("Endpoint URL is required.")

        # Validate URL syntax/scheme/headers/body before saving (skip DNS so offline editing works).
        probe_url = store.PARAM_RE.sub("sample", url)
        full_probe = http_client.resolve_relative_url(probe_url, pref_base_url())
        http_client.validate_url(
            full_probe,
            allow_localhost=True,
            resolver=lambda _h, _p: ["93.184.216.34"],
        )
        http_client.parse_headers(headers)
        http_client.validate_body(body, method)

        st = get_store()
        endpoints = st.load()
        if mode.kind == "edit":
            updated = False
            for ep in endpoints:
                if ep.id == mode.endpoint_id:
                    ep.name = name
                    ep.project = project
                    ep.method = method
                    ep.url = url
                    ep.headers = headers
                    ep.body = body
                    updated = True
                    break
            if not updated:
                raise ValueError("Endpoint to edit was not found.")
        else:
            if len(endpoints) >= store.MAX_ENDPOINTS:
                raise http_client.RequestValidationError(f"Endpoint limit reached ({store.MAX_ENDPOINTS}).")
            endpoints.append(
                store.Endpoint(
                    id=store.make_id(name, endpoints),
                    name=name,
                    project=project,
                    method=method,
                    url=url,
                    headers=headers,
                    body=body,
                )
            )
        st.save(endpoints)
        return build_endpoints_list("", store.summary_kv(endpoints, last_name=name))

    return app


if __name__ == "__main__":
    create_app().serve()
