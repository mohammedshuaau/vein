"""Unit, security, live-HTTP, persistence, and subprocess JSON-RPC tests for API Playground."""
from __future__ import annotations

from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import io
import json
import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import threading
import time
import unittest

HERE = Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

import http_client  # noqa: E402
import main as playground  # noqa: E402
import store  # noqa: E402


class _EchoHeaders(BaseHTTPRequestHandler):
    def do_GET(self) -> None:
        said = json.dumps({"path": self.path, "accept": self.headers.get_all("Accept")}).encode()
        self.send_response(200)
        self.end_headers()
        self.wfile.write(said)

    def log_message(self, *args: object) -> None:
        pass


class _MockApiHandler(BaseHTTPRequestHandler):
    def log_message(self, fmt: str, *args: object) -> None:  # silence test output
        return

    def do_GET(self) -> None:
        if self.path.startswith("/json"):
            payload = json.dumps({"ok": True, "path": self.path, "header": self.headers.get("X-Test", "")}).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Set-Cookie", "session=supersecret")
            self.send_header("X-Custom", "vein")
            self.send_header("Content-Length", str(len(payload)))
            self.end_headers()
            self.wfile.write(payload)
            return

        if self.path == "/redirect":
            self.send_response(302)
            self.send_header("Location", "http://169.254.169.254/latest/meta-data/")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return

        if self.path == "/huge":
            chunk = b"A" * (http_client.MAX_RESPONSE_BYTES + 20_000)
            self.send_response(200)
            self.send_header("Content-Type", "text/plain")
            self.send_header("Content-Length", str(len(chunk)))
            self.end_headers()
            try:
                self.wfile.write(chunk)
            except OSError:
                pass
            return

        if self.path == "/binary":
            data = b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR\xff\xfe"
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return

        if self.path == "/slow":
            time.sleep(1.6)
            self.send_response(200)
            self.send_header("Content-Length", "2")
            self.end_headers()
            try:
                self.wfile.write(b"ok")
            except OSError:
                pass
            return

        if self.path == "/slow-headers":
            try:
                self.wfile.write(b"HTTP/1.0 200 OK\r\n")
                for n in range(30):
                    self.wfile.write(f"X-{n}: y\r\n".encode())
                    self.wfile.flush()
                    time.sleep(0.2)
            except OSError:
                pass
            return

        if self.path == "/drip":
            self.send_response(200)
            self.end_headers()
            try:
                for _ in range(30):
                    self.wfile.write(b".")
                    self.wfile.flush()
                    time.sleep(0.2)
            except OSError:
                pass
            return

        self.send_response(404)
        self.send_header("Content-Length", "9")
        self.end_headers()
        self.wfile.write(b"not found")

    def do_POST(self) -> None:
        length = int(self.headers.get("Content-Length", "0"))
        body = self.rfile.read(length).decode("utf-8", errors="replace")
        reply = json.dumps(
            {
                "method": "POST",
                "path": self.path,
                "content_type": self.headers.get("Content-Type", ""),
                "body": body,
            }
        ).encode()
        self.send_response(201)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(reply)))
        self.end_headers()
        self.wfile.write(reply)


class SecurityAndValidationTests(unittest.TestCase):
    def test_blocks_unsafe_schemes_credentials_and_control_bytes(self) -> None:
        bad_urls = [
            "",
            "/relative-without-base",
            "file:///etc/passwd",
            "ftp://example.com/file",
            "javascript:alert(1)",
            "https://user:pass@example.com/api",
            "https://example.com/path\r\nX-Injected: 1",
            "https://example.com/has space",
            "https://example.com/" + ("a" * 2100),
        ]
        fake_dns = lambda _h, _p: ["93.184.216.34"]
        for bad in bad_urls:
            with self.subTest(url=bad[:60]):
                with self.assertRaises(http_client.RequestValidationError):
                    http_client.validate_url(bad, resolver=fake_dns)

    def test_ssrf_blocks_private_metadata_cgnat_ula_and_loopback_by_default(self) -> None:
        rfc1918_c = ".".join(["192", "168", "1", "5"])
        blocked_ips = [
            "127.0.0.1",
            "::1",
            "::ffff:127.0.0.1",
            "169.254.169.254",
            "fe80::1",
            "10.0.0.1",
            "172.16.0.1",
            rfc1918_c,
            "100.64.0.1",
            "fc00::1",
            "0.0.0.0",
            "224.0.0.1",
            "fe80::1%en0",
        ]
        for ip in blocked_ips:
            with self.subTest(ip=ip):
                self.assertIsNotNone(http_client.is_blocked_ip(ip, allow_localhost=False))

        # Public IPs are allowed.
        self.assertIsNone(http_client.is_blocked_ip("93.184.216.34", allow_localhost=False))
        # Loopback requires explicit opt-in, while private LAN and metadata remain blocked even with opt-in.
        self.assertIsNone(http_client.is_blocked_ip("127.0.0.1", allow_localhost=True))
        self.assertIsNone(http_client.is_blocked_ip("::1", allow_localhost=True))
        self.assertIsNotNone(http_client.is_blocked_ip("169.254.169.254", allow_localhost=True))
        self.assertIsNotNone(http_client.is_blocked_ip("10.0.0.1", allow_localhost=True))

    def test_dns_resolution_blocks_if_any_returned_ip_is_private(self) -> None:
        mixed_dns = lambda _h, _p: ["93.184.216.34", "169.254.169.254"]
        with self.assertRaises(http_client.RequestValidationError):
            http_client.validate_url("https://rebind.example.com/api", resolver=mixed_dns)

    def test_headers_support_semicolons_and_reject_injection(self) -> None:
        parsed = http_client.parse_headers("Content-Type: application/json; charset=utf-8; X-Env: staging")
        self.assertEqual(
            parsed,
            [("Content-Type", "application/json; charset=utf-8"), ("X-Env", "staging")],
        )
        for bad in [
            "Host: evil.example",
            "X-Ok: good\r\nX-Injected: bad",
            "NoColonHere",
            "Bad Name: val",
        ]:
            with self.subTest(header=bad):
                with self.assertRaises(http_client.RequestValidationError):
                    http_client.parse_headers(bad)

    def test_curl_redacts_secrets_and_quotes_safely(self) -> None:
        cmd = http_client.to_curl(
            "POST",
            "https://api.example.com/v1/items?q=a'b",
            "Authorization: Bearer topsecret; X-Trace: abc",
            '{"name":"O\'Reilly"}',
        )
        self.assertNotIn("topsecret", cmd)
        self.assertIn("Authorization: <REDACTED>", cmd)
        self.assertIn("X-Trace: abc", cmd)
        self.assertIn("-- 'https://api.example.com/v1/items?q=a'\\''b'", cmd)

    def test_url_parameter_substitution_encodes_values(self) -> None:
        out = http_client.substitute_url_params(
            "https://api.example.com/repos/{owner}/{repo}",
            {"owner": "my org", "repo": "vein/../secret"},
        )
        self.assertEqual(out, "https://api.example.com/repos/my%20org/vein%2F..%2Fsecret")

    def test_timeout_clamping(self) -> None:
        self.assertEqual(http_client.clamp_timeout("0.1"), 1.0)
        self.assertEqual(http_client.clamp_timeout("999"), 8.0)
        self.assertEqual(http_client.clamp_timeout("not-a-number"), 5.0)
        self.assertEqual(http_client.clamp_timeout("3.5"), 3.5)

    def test_parse_curl_handles_get_post_json_multiline_and_headers(self) -> None:
        p1 = http_client.parse_curl(
            '$ curl -sSL -H "Accept: application/json" \\\n  https://api.example.com/v1/status'
        )
        self.assertEqual(p1.method, "GET")
        self.assertEqual(p1.url, "https://api.example.com/v1/status")
        self.assertEqual(p1.headers_text, "Accept: application/json")
        self.assertEqual(p1.body_text, "")

        p2 = http_client.parse_curl(
            """curl --json '{"hello":"vein"}' -H 'X-Env: dev' -- https://api.example.com/echo"""
        )
        self.assertEqual(p2.method, "POST")
        self.assertEqual(p2.url, "https://api.example.com/echo")
        self.assertEqual(p2.body_text, '{"hello":"vein"}')
        self.assertIn("Content-Type: application/json", p2.headers_text)
        self.assertIn("X-Env: dev", p2.headers_text)

        p3 = http_client.parse_curl('curl -G -d "a=1" -d "b=2" https://api.example.com/search')
        self.assertEqual(p3.method, "GET")
        self.assertEqual(p3.url, "https://api.example.com/search?a=1&b=2")
        self.assertEqual(p3.body_text, "")

    def test_parse_curl_refuses_unsafe_file_proxy_credential_and_shell_flags(self) -> None:
        bad_curls = [
            "",
            "curl",
            "curl -d @/etc/passwd https://api.example.com/post",
            "curl -H @/etc/passwd https://api.example.com/get",
            "curl -F file=@/etc/passwd https://api.example.com/upload",
            "curl -o /tmp/evil https://api.example.com/get",
            "curl -K /etc/hosts https://api.example.com/get",
            "curl -x http://127.0.0.1:8080 https://api.example.com/get",
            "curl -u admin:secret https://api.example.com/get",
            "curl --unix-socket /var/run/docker.sock http://localhost/info",
            "curl --resolve api.example.com:443:127.0.0.1 https://api.example.com/",
            "curl 'unterminated quote https://api.example.com/",
        ]
        for bad in bad_curls:
            with self.subTest(curl=bad[:50]):
                with self.assertRaises(http_client.RequestValidationError):
                    http_client.parse_curl(bad)


class LiveLoopbackHttpTests(unittest.TestCase):
    server: ThreadingHTTPServer
    thread: threading.Thread
    base_url: str

    @classmethod
    def setUpClass(cls) -> None:
        cls.server = ThreadingHTTPServer(("127.0.0.1", 0), _MockApiHandler)
        port = cls.server.server_address[1]
        cls.base_url = f"http://127.0.0.1:{port}"
        cls.thread = threading.Thread(target=cls.server.serve_forever, daemon=True)
        cls.thread.start()

    @classmethod
    def tearDownClass(cls) -> None:
        cls.server.shutdown()
        cls.server.server_close()

    def test_loopback_blocked_by_default_and_allowed_when_opted_in(self) -> None:
        with self.assertRaises(http_client.RequestValidationError):
            http_client.send_request(method="GET", url=f"{self.base_url}/json", allow_localhost=False)

        resp = http_client.send_request(
            method="GET",
            url="/json",
            headers_text="X-Test: hello",
            base_url=self.base_url,
            allow_localhost=True,
        )
        self.assertEqual(resp.status, 200)
        self.assertFalse(resp.truncated)
        md, copy_body = http_client.format_response_markdown("Local JSON", resp)
        self.assertIn("200 OK", md)
        self.assertIn('"header": "hello"', copy_body)
        self.assertNotIn("supersecret", md)
        self.assertIn("<redacted>", md)

    def test_post_sends_json_body_and_defaults_content_type(self) -> None:
        resp = http_client.send_request(
            method="POST",
            url=f"{self.base_url}/submit",
            body_text='{"count": 3}',
            allow_localhost=True,
        )
        self.assertEqual(resp.status, 201)
        data = json.loads(resp.body.decode("utf-8"))
        self.assertEqual(data["content_type"], "application/json")
        self.assertEqual(data["body"], '{"count": 3}')

    def test_redirect_is_not_followed_and_oversized_response_is_capped(self) -> None:
        redir = http_client.send_request(method="GET", url=f"{self.base_url}/redirect", allow_localhost=True)
        self.assertEqual(redir.status, 302)
        md, _ = http_client.format_response_markdown("Redirect", redir)
        self.assertIn("Redirect not followed", md)

        huge = http_client.send_request(method="GET", url=f"{self.base_url}/huge", allow_localhost=True)
        self.assertTrue(huge.truncated)
        self.assertEqual(len(huge.body), http_client.MAX_RESPONSE_BYTES)

    def test_binary_payload_and_timeout_handled_cleanly(self) -> None:
        bin_resp = http_client.send_request(method="GET", url=f"{self.base_url}/binary", allow_localhost=True)
        md, _ = http_client.format_response_markdown("Binary", bin_resp)
        self.assertIn("binary response", md)
        self.assertIn("## Response", md)

        with self.assertRaises(http_client.RequestValidationError) as ctx:
            http_client.send_request(
                method="GET",
                url=f"{self.base_url}/slow",
                timeout_s=1.0,
                allow_localhost=True,
            )
        self.assertIn("timed out", str(ctx.exception).lower())


class StoreAndEndToEndSubprocessTests(unittest.TestCase):
    def test_store_preserves_corrupt_file_and_sets_private_mode(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            st = store.EndpointStore(folder)
            st.path.write_text("{corrupt json", encoding="utf-8")
            loaded = st.load()
            self.assertGreaterEqual(len(loaded), 3)
            backups = list(folder.glob("endpoints.corrupt.*.json"))
            self.assertEqual(len(backups), 1)

            st.save(loaded)
            if os.name == "posix":
                mode = stat.S_IMODE(st.path.stat().st_mode)
                self.assertEqual(mode, 0o600)

    def test_a_server_that_only_drips_is_given_up_in_time(self) -> None:
        server = ThreadingHTTPServer(("127.0.0.1", 0), _MockApiHandler)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            for path in ("drip", "slow-headers"):
                began = time.monotonic()
                with self.assertRaisesRegex(http_client.RequestValidationError, "timed out"):
                    http_client.send_request(method="GET", url=f"http://127.0.0.1:{server.server_address[1]}/{path}", timeout_s=1.0, allow_localhost=True)
                self.assertLess(time.monotonic() - began, 1.8)
        finally:
            server.shutdown()
            server.server_close()

    def test_a_pasted_curl_command_sends_what_curl_sends(self) -> None:
        def body_and_type(line: str) -> tuple[str, str]:
            got = http_client.parse_curl(line)
            kinds = [v for k, v in http_client.parse_headers(got.headers_text) if k.lower() == "content-type"]
            return got.body_text, kinds[0] if kinds else ""

        form = "application/x-www-form-urlencoded"
        self.assertEqual(body_and_type("curl -d 'a=1&b=2' https://x.example"), ("a=1&b=2", form))
        self.assertEqual(body_and_type("curl --data-urlencode 'q=a b&c' https://x.example"), ("q=a%20b%26c", form))
        self.assertEqual(body_and_type("curl -H 'content-type: text/csv' -d 'a' https://x.example"), ("a", "text/csv"))
        self.assertEqual(body_and_type(r"""curl --data-raw $'{"a":"it\'s \u0021\n"}' https://x.example""")[0], '{"a":"it\'s !\n"}')
        self.assertEqual(body_and_type("""curl -d "costs \\$'5" https://x.example""")[0], "costs $'5")
        self.assertEqual(http_client.parse_curl("curl -G --data-urlencode 'q=a b' https://x.example/s").url, "https://x.example/s?q=a%20b")
        with self.assertRaises(http_client.RequestValidationError):
            http_client.parse_curl("curl --data-urlencode 'q@secret.txt' https://x.example")
        self.assertEqual(http_client.parse_curl("curl -d '' https://x.example/start").method, "POST")

    def test_a_command_copied_from_a_browser_keeps_its_headers_whole(self) -> None:
        agent = "Mozilla/5.0 (Macintosh; Intel Mac OS X 10.15; rv:128.0) Gecko/20100101 Firefox/128.0"
        got = http_client.parse_curl(f"curl -H 'User-Agent: {agent}' -H 'Accept-Encoding: gzip, br' -H 'Accept: */*' https://x.example")
        want = [("User-Agent", agent), ("Accept", "*/*")]
        self.assertEqual(http_client.parse_headers(got.headers_text), want)
        # In one line, as a saved endpoint and the form hold them.
        self.assertEqual(http_client.parse_headers(got.headers_text.replace("\n", "; ")), want)

    def test_a_host_with_other_letters_travels_in_its_own_form(self) -> None:
        target = http_client.validate_url("https://b\u00fccher.example/a", resolver=lambda host, port: ["93.184.216.34"])
        self.assertEqual((target.hostname, target.host_header), ("xn--bcher-kva.example", "xn--bcher-kva.example"))
        with self.assertRaises(http_client.RequestValidationError):
            http_client.validate_url("https://" + "\u00fc" * 80 + ".example/", resolver=lambda host, port: ["93.184.216.34"])
        # Another name than the one typed is never asked, and capitals are the same name.
        with self.assertRaises(http_client.RequestValidationError):
            http_client.validate_url("https://stra\u00dfe.example/", resolver=lambda host, port: ["93.184.216.34"])
        self.assertEqual(http_client.validate_url("https://B\u00dcCHER.example/", resolver=lambda host, port: ["93.184.216.34"]).hostname, "xn--bcher-kva.example")

    def test_given_headers_take_the_place_of_ours_and_letters_travel_as_bytes(self) -> None:
        server = ThreadingHTTPServer(("127.0.0.1", 0), _EchoHeaders)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            resp = http_client.send_request(method="GET", url=f"http://127.0.0.1:{server.server_address[1]}/caf\u00e9?a=%20", headers_text="accept: text/html", allow_localhost=True)
        finally:
            server.shutdown()
            server.server_close()
        self.assertEqual(json.loads(resp.body), {"path": "/caf%C3%A9?a=%20", "accept": ["text/html"]})
        with self.assertRaises(http_client.RequestValidationError):
            http_client.parse_headers("X-Name: \u2603")

    def test_an_answer_that_is_too_long_when_indented_is_copied_as_it_came(self) -> None:
        raw = json.dumps([{"a": n} for n in range(6000)], separators=(",", ":")).encode()
        self.assertLess(len(raw), http_client.MAX_RESPONSE_BYTES)
        _, copied = http_client.format_body_preview(raw, [("Content-Type", "application/json")])
        self.assertEqual(json.loads(copied)[5999], {"a": 5999})
        self.assertLessEqual(len(copied.encode()), 65_536)

    def test_full_jsonrpc_lifecycle_over_real_subprocess_pipes(self) -> None:
        server = ThreadingHTTPServer(("127.0.0.1", 0), _MockApiHandler)
        port = server.server_address[1]
        base = f"http://127.0.0.1:{port}"
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            with tempfile.TemporaryDirectory() as tmp:
                env = {
                    "PATH": os.environ.get("PATH", ""),
                    "PYTHONDONTWRITEBYTECODE": "1",
                    "VEIN": "1",
                    "VEIN_VERSION": "0.23.0",
                    "VEIN_DARK": "1",
                    "VEIN_DATA": tmp,
                    "VEIN_EXTENSION": "api-playground",
                }
                with subprocess.Popen(
                    [sys.executable, str(HERE / "main.py")],
                    stdin=subprocess.PIPE,
                    stdout=subprocess.PIPE,
                    stderr=subprocess.PIPE,
                    text=True,
                    env=env,
                    cwd=str(HERE),
                ) as proc:
                    assert proc.stdin is not None and proc.stdout is not None and proc.stderr is not None

                    form = ""

                    def rpc(req_id: int, method: str, params: dict) -> dict:
                        # As Vein does it: the name of the form that is open goes back with what was filled in.
                        nonlocal form
                        if method == "submit":
                            params = {"form": form, **params}
                        line = json.dumps({"jsonrpc": "2.0", "id": req_id, "method": method, "params": params})
                        proc.stdin.write(line + "\n")
                        proc.stdin.flush()
                        reply_line = proc.stdout.readline()
                        self.assertTrue(reply_line, "Subprocess closed stdout unexpectedly")
                        reply = json.loads(reply_line)
                        form = reply.get("result", {}).get("form", form)
                        return reply

                    try:
                        t0 = time.monotonic()
                        # 1. Open endpoints list with allow_localhost=yes preference.
                        r1 = rpc(1, "open", {"command": "endpoints", "prefs": {"allow_localhost": "yes", "timeout_s": "3"}})
                        open_ms = (time.monotonic() - t0) * 1000
                        self.assertLess(open_ms, 1000.0)
                        self.assertEqual(r1["result"]["view"], "list")
                        self.assertGreaterEqual(len(r1["result"]["items"]), 3)
                        self.assertIn("storage_set", r1["result"])

                        # 2. Create a new templated endpoint via Form submit (5-field form fits all skins).
                        r2 = rpc(2, "action", {"command": "endpoints", "id": "__new__", "action": "Create", "target": "open:new"})
                        self.assertEqual(r2["result"]["view"], "form")
                        self.assertEqual(len(r2["result"]["fields"]), 5)

                        r3 = rpc(
                            3,
                            "submit",
                            {
                                "command": "endpoints",
                                "values": {
                                    "name": "Tests / Local Echo",
                                    "method": "GET",
                                    "url": f"{base}/json/{{item}}",
                                    "headers": "X-Test: vein-live",
                                    "body": "",
                                },
                            },
                        )
                        self.assertEqual(r3["result"]["view"], "list")
                        created = [it for it in r3["result"]["items"] if "[Tests] Local Echo" in it["title"]]
                        self.assertEqual(len(created), 1)
                        eid = created[0]["id"]

                        # 3. Duplicate and edit endpoints.
                        r_dup = rpc(31, "action", {"command": "endpoints", "id": eid, "action": "Duplicate", "target": f"dup:{eid}"})
                        self.assertEqual(r_dup["result"]["view"], "list")
                        self.assertTrue(any("Local Echo (Copy)" in it["title"] for it in r_dup["result"]["items"]))

                        r_edit_form = rpc(32, "action", {"command": "endpoints", "id": eid, "action": "Edit", "target": f"edit:{eid}"})
                        self.assertEqual(r_edit_form["result"]["view"], "form")
                        r_edit_save = rpc(
                            33,
                            "submit",
                            {
                                "command": "endpoints",
                                "values": {
                                    "name": "Tests / Local Echo Edited",
                                    "method": "GET",
                                    "url": f"{base}/json/{{item}}",
                                    "headers": "X-Test: vein-live",
                                    "body": "",
                                },
                            },
                        )
                        self.assertTrue(any("[Tests] Local Echo Edited" in it["title"] for it in r_edit_save["result"]["items"]))

                        # 4. Filter via live query.
                        r4 = rpc(4, "query", {"command": "endpoints", "text": "Local Echo Edited"})
                        self.assertEqual(len(r4["result"]["items"]), 1)

                        # 5. Trigger Send -> opens {item} params Form -> submit -> returns live HTTP Detail!
                        r5 = rpc(5, "action", {"command": "endpoints", "id": eid, "action": "Fill Params & Send", "target": f"send:{eid}"})
                        self.assertEqual(r5["result"]["view"], "form")
                        self.assertEqual(r5["result"]["fields"][0]["name"], "p_item")

                        # Another form in between, and the one from before is still what it was.
                        rpc(51, "open", {"command": "quick", "prefs": {"allow_localhost": "yes", "timeout_s": "3"}})
                        r6 = rpc(6, "submit", {"command": "endpoints", "form": r5["result"]["form"], "values": {"p_item": "widget 1"}})
                        self.assertEqual(r6["result"]["view"], "detail")
                        self.assertIn("200 OK", r6["result"]["markdown"])
                        self.assertIn("/json/widget%201", r6["result"]["markdown"])
                        self.assertIn("vein-live", r6["result"]["markdown"])
                        self.assertNotIn("supersecret", r6["result"]["markdown"])

                        # 6. Re-run directly from Detail view.
                        r7 = rpc(7, "action", {"command": "endpoints", "id": "", "action": "Re-run Request", "target": next(a["target"] for a in r6["result"]["actions"] if a["title"] == "Re-run Request")})
                        self.assertEqual(r7["result"]["view"], "detail")
                        self.assertIn("200 OK", r7["result"]["markdown"])

                        # 7. Delete requires explicit confirmation step.
                        r8 = rpc(8, "action", {"command": "endpoints", "id": eid, "action": "Delete", "target": f"askdel:{eid}"})
                        self.assertEqual(r8["result"]["view"], "detail")
                        self.assertIn("Delete `Local Echo Edited`?", r8["result"]["markdown"])

                        r9 = rpc(9, "action", {"command": "endpoints", "id": "", "action": "Confirm", "target": f"confirmdel:{eid}"})
                        self.assertEqual(r9["result"]["view"], "list")
                        self.assertFalse(any(it["id"] == eid for it in r9["result"]["items"]))

                        # 8. Quick one-off POST request through `quick` command.
                        r10 = rpc(10, "open", {"command": "quick", "prefs": {"allow_localhost": "yes", "timeout_s": "3"}})
                        self.assertEqual(r10["result"]["view"], "form")
                        r11 = rpc(
                            11,
                            "submit",
                            {
                                "command": "quick",
                                "values": {
                                    "method": "POST",
                                    "url": f"{base}/quick",
                                    "headers": "",
                                    "body": '{"mode":"quick"}',
                                },
                            },
                        )
                        self.assertEqual(r11["result"]["view"], "detail")
                        self.assertIn("201 Created", r11["result"]["markdown"])

                        # 9. Regression: filtering to 'github' then opening `new` must show the newly saved endpoint.
                        rpc(120, "query", {"command": "endpoints", "text": "github"})
                        r121 = rpc(121, "open", {"command": "new", "prefs": {"allow_localhost": "yes", "timeout_s": "3"}})
                        self.assertEqual(r121["result"]["view"], "form")
                        r122 = rpc(
                            122,
                            "submit",
                            {
                                "command": "new",
                                "values": {
                                    "name": "QA / Fresh After Filter",
                                    "method": "GET",
                                    "url": f"{base}/json",
                                    "headers": "",
                                    "body": "",
                                },
                            },
                        )
                        self.assertTrue(any("[QA] Fresh After Filter" in it["title"] for it in r122["result"]["items"]))

                        # 10. Import & run directly from a pasted curl command via `curl` command.
                        r130 = rpc(130, "open", {"command": "curl", "prefs": {"allow_localhost": "yes", "timeout_s": "3"}})
                        self.assertEqual(r130["result"]["view"], "form")
                        r131 = rpc(
                            131,
                            "submit",
                            {
                                "command": "curl",
                                "values": {
                                    "curl": f'curl -X POST -H "X-Test: from-curl" -d \'{{"via":"curl"}}\' {base}/curl-hit',
                                    "mode": "save_run",
                                    "name": "QA / Pasted Curl",
                                },
                            },
                        )
                        self.assertEqual(r131["result"]["view"], "detail")
                        self.assertIn("201 Created", r131["result"]["markdown"])
                        self.assertIn("## Request Payload", r131["result"]["markdown"])
                        self.assertIn('"via": "curl"', r131["result"]["markdown"])
                        self.assertIn("```json", r131["result"]["markdown"])
                        self.assertIn('\\"via\\":\\"curl\\"', r131["result"]["markdown"])

                        # 11. Pasting a full curl command into Quick API Request URL box also auto-parses & runs!
                        rpc(132, "open", {"command": "quick", "prefs": {"allow_localhost": "yes", "timeout_s": "3"}})
                        r133 = rpc(
                            133,
                            "submit",
                            {
                                "command": "quick",
                                "values": {
                                    "method": "GET",
                                    "url": f'curl -H "X-Test: auto-curl" {base}/json',
                                    "headers": "",
                                    "body": "",
                                },
                            },
                        )
                        self.assertEqual(r133["result"]["view"], "detail")
                        self.assertIn("auto-curl", r133["result"]["markdown"])

                        # 12. Malformed JSON line does not crash process; subsequent request still works.
                        proc.stdin.write("{not json\n")
                        proc.stdin.flush()
                        r12 = rpc(12, "open", {"command": "new", "prefs": {"allow_localhost": "yes", "timeout_s": "3"}})
                        self.assertEqual(r12["result"]["view"], "form")

                        # 11. Clean close.
                        proc.stdin.write(json.dumps({"jsonrpc": "2.0", "method": "close", "params": {"command": "endpoints"}}) + "\n")
                        proc.stdin.flush()
                    finally:
                        proc.stdin.close()
                        proc.wait(timeout=5)
                    self.assertEqual(proc.returncode, 0)
        finally:
            server.shutdown()
            server.server_close()


if __name__ == "__main__":
    unittest.main()
