"""Cross-platform, SSRF-hardened, bounded HTTP/HTTPS client for API Playground.

Uses only the Python 3.10+ standard library (zero external dependencies).
Security invariants:
- Allows only `http://` and `https://` URLs with no embedded credentials or control bytes.
- Resolves DNS before connecting, validates every resolved IPv4/IPv6 address (including
  IPv4-mapped IPv6), blocks private/link-local/CGNAT/metadata/multicast addresses, and
  blocks loopback (`127.0.0.1`, `::1`, `localhost`) unless explicitly opted in.
- Connects directly to the validated IP while preserving `Host` and TLS SNI verification
  to prevent DNS rebinding TOCTOU.
- Never follows HTTP redirects automatically and ignores ambient proxy variables.
- Bounds timeout (1-8 s), request headers/body, and streamed response size (64 KiB).
- Redacts sensitive headers in generated `curl` commands and Markdown views.
"""
from __future__ import annotations

from dataclasses import dataclass, field
import http.client
import ipaddress
import json
import re
import shlex
import socket
import ssl
import threading
import time
import unicodedata
from typing import Callable
from urllib.parse import quote, urlsplit

ALLOWED_METHODS = ("GET", "POST", "PUT", "PATCH", "DELETE", "HEAD", "OPTIONS")
MAX_URL_BYTES = 2048
MAX_HEADERS = 16
MAX_HEADER_VALUE = 1024
MAX_REQUEST_BODY = 32_768
MAX_RESPONSE_BYTES = 65_536
MAX_DISPLAY_BODY = 32_768
MIN_TIMEOUT_S = 1.0
MAX_TIMEOUT_S = 8.0
DEFAULT_TIMEOUT_S = 5.0

HEADER_NAME_RE = re.compile(r"^[A-Za-z0-9!#$%&'*+\-.^_`|~]{1,64}$")
# Not within brackets: `User-Agent: Mozilla/5.0 (X11; rv:128.0)` is one header.
HEADER_SPLIT_RE = re.compile(r";\s*(?=[A-Za-z0-9!#$%&'*+\-.^_`|~]{1,64}\s*:)(?![^()]*\))")
SENSITIVE_HEADERS = frozenset(
    {
        "authorization",
        "proxy-authorization",
        "cookie",
        "set-cookie",
        "x-api-key",
        "api-key",
        "x-auth-token",
        "x-access-token",
        "x-secret",
        "x-token",
    }
)
CGNAT_NET = ipaddress.ip_network("100.64.0.0/10")
ULA_NET = ipaddress.ip_network("fc00::/7")

Resolver = Callable[[str, int], list[str]]


class RequestValidationError(ValueError):
    """Raised when a URL, method, header, body, or resolved host fails validation."""


@dataclass
class ValidatedTarget:
    scheme: str
    hostname: str
    port: int
    path_and_query: str
    url: str
    host_header: str
    connect_ip: str


@dataclass
class HttpResponse:
    status: int
    reason: str
    elapsed_ms: int
    url: str
    method: str
    resolved_ip: str
    headers: list[tuple[str, str]] = field(default_factory=list)
    body: bytes = b""
    truncated: bool = False


def clamp_timeout(raw: str | float | int | None) -> float:
    """Clamps user timeout into [1.0, 8.0] s so replies finish inside Vein's 10 s limit."""
    if raw is None or str(raw).strip() == "":
        return DEFAULT_TIMEOUT_S
    try:
        val = float(str(raw).strip())
    except ValueError:
        return DEFAULT_TIMEOUT_S
    if val != val:  # NaN
        return DEFAULT_TIMEOUT_S
    return max(MIN_TIMEOUT_S, min(MAX_TIMEOUT_S, val))


def is_truthy(raw: str | None) -> bool:
    return (raw or "").strip().lower() in ("1", "true", "yes", "on")


def has_control_chars(text: str) -> bool:
    return any(ord(ch) < 32 or ord(ch) == 127 for ch in text)


def is_sensitive_header(name: str) -> bool:
    low = name.strip().lower()
    return low in SENSITIVE_HEADERS or "token" in low or "secret" in low or "auth" in low


def normalize_method(raw: str) -> str:
    method = raw.strip().upper() or "GET"
    if method not in ALLOWED_METHODS:
        allowed = ", ".join(ALLOWED_METHODS)
        raise RequestValidationError(f"Unsupported HTTP method '{method}'. Allowed: {allowed}.")
    return method


def resolve_relative_url(raw_url: str, base_url: str = "") -> str:
    url = raw_url.strip()
    if url.startswith("/") and base_url.strip():
        return base_url.strip().rstrip("/") + url
    return url


def is_blocked_ip(raw_ip: str, allow_localhost: bool = False) -> str | None:
    """Returns a plain-English block reason if the IP is disallowed, or None when allowed."""
    cleaned = raw_ip.strip()
    if "%" in cleaned:
        return "IPv6 zone identifiers are not allowed."
    try:
        addr = ipaddress.ip_address(cleaned)
    except ValueError:
        return f"Invalid IP address: {cleaned}"

    if isinstance(addr, ipaddress.IPv6Address) and addr.ipv4_mapped is not None:
        addr = addr.ipv4_mapped

    if addr.is_loopback:
        if allow_localhost:
            return None
        return "Blocked loopback address (set preference allow_localhost = yes to test local servers)."
    if addr.is_link_local:
        return "Blocked link-local or cloud metadata address."
    if addr.is_unspecified:
        return "Blocked unspecified address."
    if addr.is_multicast or addr.is_reserved:
        return "Blocked multicast or reserved address."
    if isinstance(addr, ipaddress.IPv4Address) and addr in CGNAT_NET:
        return "Blocked carrier-grade NAT private address."
    if isinstance(addr, ipaddress.IPv6Address) and addr in ULA_NET:
        return "Blocked private IPv6 ULA address."
    if addr.is_private or not addr.is_global:
        return "Blocked private network address."
    return None


def default_resolver(hostname: str, port: int) -> list[str]:
    infos = socket.getaddrinfo(hostname, port, type=socket.SOCK_STREAM)
    ips: list[str] = []
    for info in infos:
        sockaddr = info[4]
        if sockaddr and isinstance(sockaddr[0], str) and sockaddr[0] not in ips:
            ips.append(sockaddr[0])
    return ips


def validate_url(
    raw_url: str,
    *,
    base_url: str = "",
    allow_localhost: bool = False,
    resolver: Resolver | None = None,
) -> ValidatedTarget:
    """Validates URL syntax, scheme, port, and every DNS-resolved IP address."""
    full = resolve_relative_url(raw_url, base_url)
    if not full:
        raise RequestValidationError("Enter an http:// or https:// URL.")
    if full.startswith("/"):
        raise RequestValidationError("Relative paths require setting the 'default_base_url' preference first.")
    if len(full.encode("utf-8")) > MAX_URL_BYTES:
        raise RequestValidationError(f"URL exceeds {MAX_URL_BYTES} bytes.")
    if has_control_chars(full) or any(ch.isspace() for ch in full):
        raise RequestValidationError("URL cannot contain spaces or control characters.")

    parsed = urlsplit(full)
    scheme = parsed.scheme.lower()
    if scheme not in ("http", "https"):
        raise RequestValidationError("Only http:// and https:// URLs are allowed.")
    if parsed.username is not None or parsed.password is not None:
        raise RequestValidationError("Credentials in the URL are not allowed.")

    hostname = (parsed.hostname or "").strip().rstrip(".")
    if not hostname or "%" in hostname:
        raise RequestValidationError("URL must include a valid host name.")
    if not hostname.isascii():
        # Names with other letters travel in a form of their own.
        try:
            typed = hostname.lower()
            hostname = hostname.encode("idna").decode("ascii")
            # Python follows older rules, by which some letters become others, such as ß. That would be the server of somebody else.
            if hostname.encode("ascii").decode("idna") != unicodedata.normalize("NFKC", typed):
                raise RequestValidationError(f"Write '{typed[:60]}' in the form that begins with xn--, because its letters can mean two different names.")
        except UnicodeError as exc:
            raise RequestValidationError(f"'{hostname[:60]}' is not a valid host name.") from exc

    try:
        port = parsed.port
    except ValueError as exc:
        raise RequestValidationError("URL has an invalid port number.") from exc
    default_port = 443 if scheme == "https" else 80
    final_port = port if port is not None else default_port
    if final_port < 1 or final_port > 65535:
        raise RequestValidationError("Port must be between 1 and 65535.")

    low_host = hostname.lower()
    if (low_host == "localhost" or low_host.endswith(".localhost")) and not allow_localhost:
        raise RequestValidationError(
            "Blocked localhost target (set preference allow_localhost = yes to test local servers)."
        )

    resolve_fn = resolver if resolver is not None else default_resolver
    try:
        ips = resolve_fn(hostname, final_port)
    except OSError as exc:
        raise RequestValidationError(f"Could not resolve host '{hostname}': {exc}") from exc
    if not ips:
        raise RequestValidationError(f"Host '{hostname}' did not resolve to any IP address.")

    for ip_str in ips:
        reason = is_blocked_ip(ip_str, allow_localhost=allow_localhost)
        if reason is not None:
            raise RequestValidationError(reason)

    path = parsed.path or "/"
    path_and_query = f"{path}?{parsed.query}" if parsed.query else path
    # Letters such as é travel as the bytes they stand for. What is written that way already stays.
    path_and_query = quote(path_and_query, safe="/?%:@!$&'()*+,;=~-._[]{}|\\^`\"<>")
    host_display = f"[{hostname}]" if ":" in hostname else hostname
    host_header = host_display if final_port == default_port else f"{host_display}:{final_port}"
    return ValidatedTarget(
        scheme=scheme,
        hostname=hostname,
        port=final_port,
        path_and_query=path_and_query,
        url=full,
        host_header=host_header,
        connect_ip=ips[0],
    )


def parse_headers(raw: str) -> list[tuple[str, str]]:
    """Parses `Key: Value; Key2: Value2` or newline-separated headers without breaking `; charset=utf-8`."""
    if "\r" in raw or "\x00" in raw:
        raise RequestValidationError("Headers cannot contain carriage returns or null bytes.")
    text = raw.strip()
    if not text:
        return []
    entries: list[str] = []
    for line in text.split("\n"):
        line = line.strip()
        if not line:
            continue
        for part in HEADER_SPLIT_RE.split(line):
            item = part.strip()
            if item:
                entries.append(item)

    if len(entries) > MAX_HEADERS:
        raise RequestValidationError(f"Too many headers (maximum {MAX_HEADERS}).")

    out: list[tuple[str, str]] = []
    for entry in entries:
        if ":" not in entry:
            raise RequestValidationError(f"Header '{entry[:40]}' must use 'Name: Value' format.")
        name, val = entry.split(":", 1)
        name = name.strip()
        val = val.strip()
        if not HEADER_NAME_RE.match(name):
            raise RequestValidationError(f"Invalid header name '{name[:40]}'.")
        if name.lower() == "host":
            raise RequestValidationError("Custom Host header is not allowed.")
        if has_control_chars(val) or len(val.encode("utf-8")) > MAX_HEADER_VALUE:
            raise RequestValidationError(f"Header '{name}' value is invalid or too long.")
        if not val.isascii():
            raise RequestValidationError(f"Header '{name}' can only hold plain letters, digits and signs.")
        out.append((name, val))
    return out


def validate_body(raw_body: str, method: str) -> bytes:
    if not raw_body:
        return b""
    if method in ("GET", "HEAD", "OPTIONS") and raw_body.strip():
        raise RequestValidationError(f"{method} requests should not include a payload.")
    encoded = raw_body.encode("utf-8")
    if len(encoded) > MAX_REQUEST_BODY:
        raise RequestValidationError(f"Request payload exceeds {MAX_REQUEST_BODY} bytes.")
    return encoded


class _PinnedHTTPSConnection(http.client.HTTPSConnection):
    """Connects to a pre-validated IP while verifying TLS against the original hostname (SNI)."""

    def __init__(
        self,
        connect_ip: str,
        sni_hostname: str,
        port: int,
        timeout: float,
        context: ssl.SSLContext,
    ) -> None:
        super().__init__(connect_ip, port=port, timeout=timeout, context=context)
        self._connect_ip = connect_ip
        self._sni_hostname = sni_hostname

    def connect(self) -> None:
        raw_sock = socket.create_connection((self._connect_ip, self.port), self.timeout, self.source_address)
        try:
            self.sock = self._context.wrap_socket(raw_sock, server_hostname=self._sni_hostname)
        except Exception:
            raw_sock.close()
            raise


def send_request(
    *,
    method: str,
    url: str,
    headers_text: str = "",
    body_text: str = "",
    timeout_s: float = DEFAULT_TIMEOUT_S,
    base_url: str = "",
    allow_localhost: bool = False,
    resolver: Resolver | None = None,
) -> HttpResponse:
    """Validates and executes one bounded HTTP/HTTPS request with zero automatic redirects."""
    clean_method = normalize_method(method)
    target = validate_url(
        url,
        base_url=base_url,
        allow_localhost=allow_localhost,
        resolver=resolver,
    )
    headers = parse_headers(headers_text)
    body = validate_body(body_text, clean_method)
    bounded_timeout = clamp_timeout(timeout_s)

    send_headers: dict[str, str] = {
        "Host": target.host_header,
        "User-Agent": "Vein-API-Playground/1.0",
        "Accept": "application/json, text/plain;q=0.9, */*;q=0.8",
        "Connection": "close",
    }
    has_ct = False
    for k, v in headers:
        # Names of headers do not mind capitals, so a given one takes the place of ours.
        send_headers = {name: val for name, val in send_headers.items() if name.lower() != k.lower()}
        send_headers[k] = v
        if k.lower() == "content-type":
            has_ct = True
    if body and not has_ct:
        stripped = body_text.lstrip()
        if stripped.startswith(("{", "[")):
            send_headers["Content-Type"] = "application/json"
        else:
            send_headers["Content-Type"] = "text/plain; charset=utf-8"

    t0 = time.monotonic()
    deadline = t0 + bounded_timeout
    cutter: threading.Timer | None = None
    conn: http.client.HTTPConnection
    if target.scheme == "https":
        ctx = ssl.create_default_context()
        conn = _PinnedHTTPSConnection(
            connect_ip=target.connect_ip,
            sni_hostname=target.hostname,
            port=target.port,
            timeout=bounded_timeout,
            context=ctx,
        )
    else:
        conn = http.client.HTTPConnection(target.connect_ip, port=target.port, timeout=bounded_timeout)

    try:
        conn.connect()
        # Each wait has the limit of the connection. A server that sends a little now and then is cut off at this one.
        sock = conn.sock
        cutter = threading.Timer(max(0.0, deadline - time.monotonic()), _cut, [sock])
        cutter.daemon = True
        cutter.start()
        conn.request(clean_method, target.path_and_query, body=body if body else None, headers=send_headers)
        resp = conn.getresponse()
        chunks: list[bytes] = []
        total = 0
        truncated = False
        while True:
            want = min(8192, (MAX_RESPONSE_BYTES + 1) - total)
            if want <= 0:
                truncated = True
                break
            chunk = resp.read1(want)
            if not chunk:
                break
            if total + len(chunk) > MAX_RESPONSE_BYTES:
                keep = MAX_RESPONSE_BYTES - total
                if keep > 0:
                    chunks.append(chunk[:keep])
                truncated = True
                break
            chunks.append(chunk)
            total += len(chunk)

        if time.monotonic() >= deadline:
            raise socket.timeout
        elapsed_ms = max(0, int((time.monotonic() - t0) * 1000))
        return HttpResponse(
            status=resp.status,
            reason=resp.reason or "",
            elapsed_ms=elapsed_ms,
            url=target.url,
            method=clean_method,
            resolved_ip=target.connect_ip,
            headers=list(resp.getheaders()),
            body=b"".join(chunks),
            truncated=truncated,
        )
    except socket.timeout as exc:
        raise RequestValidationError(f"Request timed out after {bounded_timeout:g} s.") from exc
    except ssl.SSLError as exc:
        raise RequestValidationError(f"TLS verification failed: {exc.reason or exc}") from exc
    except (OSError, http.client.HTTPException) as exc:
        if time.monotonic() >= deadline:
            raise RequestValidationError(f"Request timed out after {bounded_timeout:g} s.") from exc
        raise RequestValidationError(f"Network error: {exc}") from exc
    finally:
        if cutter is not None:
            cutter.cancel()
        conn.close()


def _cut(sock: socket.socket) -> None:
    try:
        sock.shutdown(socket.SHUT_RDWR)
    except OSError:
        pass


def _shell_quote(text: str) -> str:
    return "'" + text.replace("'", "'\\''") + "'"


def to_curl(method: str, url: str, headers_text: str = "", body_text: str = "") -> str:
    """Builds a POSIX-safe `curl` command with sensitive headers redacted."""
    clean_method = method.strip().upper() or "GET"
    parts = ["curl", "-i", "-X", _shell_quote(clean_method)]
    try:
        headers = parse_headers(headers_text)
    except RequestValidationError:
        headers = []
    for name, val in headers:
        shown = "<REDACTED>" if is_sensitive_header(name) else val
        parts.extend(["-H", _shell_quote(f"{name}: {shown}")])
    if body_text.strip() and clean_method not in ("GET", "HEAD", "OPTIONS"):
        parts.extend(["--data-raw", _shell_quote(body_text)])
    parts.extend(["--", _shell_quote(url.strip())])
    return " ".join(parts)


def format_body_preview(body: bytes, headers: list[tuple[str, str]]) -> tuple[str, str]:
    """Returns `(display_text, copy_text)` cleanly handling JSON, plain text, and binary."""
    if not body:
        return ("(empty response)", "")
    content_type = ""
    for k, v in headers:
        if k.lower() == "content-type":
            content_type = v.strip()
            break

    if b"\x00" in body:
        preview_hex = body[:32].hex(" ")
        msg = f"(binary response: {len(body)} bytes, {content_type or 'unknown type'})\nHex head: {preview_hex}"
        return (msg, preview_hex)

    try:
        text = body.decode("utf-8")
    except UnicodeDecodeError:
        preview_hex = body[:32].hex(" ")
        msg = f"(non-UTF-8 response: {len(body)} bytes, {content_type or 'unknown type'})\nHex head: {preview_hex}"
        return (msg, preview_hex)

    stripped = text.strip()
    if stripped.startswith(("{", "[")) or "json" in content_type.lower():
        try:
            parsed = json.loads(stripped)
            pretty = json.dumps(parsed, indent=2, ensure_ascii=False)
            shown = pretty[:MAX_DISPLAY_BODY]
            if len(pretty) > MAX_DISPLAY_BODY:
                shown += "\n… (preview truncated)"
            # An action holds 64 KB, and half of a JSON is none.
            return (shown, pretty if len(pretty.encode("utf-8")) <= MAX_RESPONSE_BYTES else text)
        except ValueError:
            pass

    shown = text[:MAX_DISPLAY_BODY]
    if len(text) > MAX_DISPLAY_BODY:
        shown += "\n… (preview truncated)"
    return (shown, text)


def format_response_markdown(name: str, resp: HttpResponse, request_payload: str = "") -> tuple[str, str]:
    """Formats an HttpResponse into clean Markdown for Vein's Detail view and returns `(md, copy_body)`."""
    body_preview, copy_body = format_body_preview(resp.body, resp.headers)
    status_icon = "🟢" if 200 <= resp.status < 300 else ("🟡" if 300 <= resp.status < 400 else "🔴")
    size_label = f"{len(resp.body)} B" + (" (capped at 64 KiB)" if resp.truncated else "")

    lines = [
        f"# {status_icon} {resp.status} {resp.reason}".strip(),
        "",
        f"**{name}** · `{resp.method} {resp.url}`",
        "",
        f"- **Time:** {resp.elapsed_ms} ms",
        f"- **Size:** {size_label}",
        f"- **Resolved IP:** `{resp.resolved_ip}`",
    ]
    if 300 <= resp.status < 400:
        location = next((v for k, v in resp.headers if k.lower() == "location"), "")
        if location:
            lines.append(f"- **Redirect not followed:** `{location}`")

    if request_payload.strip():
        req_trimmed = request_payload.strip()
        req_lang = ""
        req_shown = req_trimmed
        if req_trimmed.startswith(("{", "[")):
            try:
                req_shown = json.dumps(json.loads(req_trimmed), indent=2, ensure_ascii=False)
                req_lang = "json"
            except ValueError:
                pass
        elif req_trimmed.startswith("<"):
            req_lang = "xml"
        if len(req_shown) > 8192:
            req_shown = req_shown[:8192] + "\n… (preview truncated)"
        lines.extend(["", "## Request Payload", "", f"```{req_lang}", req_shown, "```"])

    lines.extend(["", "## Response Headers", ""])

    shown_headers = resp.headers[:16]
    if not shown_headers:
        lines.append("- *(none)*")
    else:
        for k, v in shown_headers:
            safe_val = "<redacted>" if is_sensitive_header(k) else v[:200]
            lines.append(f"- **{k}:** `{safe_val}`")
        if len(resp.headers) > 16:
            lines.append(f"- *… and {len(resp.headers) - 16} more headers*")

    ct = next((v.lower() for k, v in resp.headers if k.lower() == "content-type"), "")
    trimmed_body = body_preview.lstrip()
    fence_lang = (
        "json"
        if ("json" in ct or trimmed_body.startswith(("{", "[")))
        else ("xml" if ("xml" in ct or "html" in ct or trimmed_body.startswith("<")) else "")
    )
    lines.extend(["", "## Response", "", f"```{fence_lang}", body_preview, "```"])
    return ("\n".join(lines), copy_body)


def substitute_url_params(url_template: str, params: dict[str, str]) -> str:
    """Replaces `{param}` tokens in a URL template with URL-encoded values."""
    def _replace(match: re.Match[str]) -> str:
        key = match.group(1)
        val = params.get(key, "").strip()
        if not val:
            raise RequestValidationError(f"Parameter '{key}' is required.")
        return quote(val, safe="")

    return re.sub(r"\{([A-Za-z0-9_-]{1,32})\}", _replace, url_template)


@dataclass
class ParsedCurl:
    method: str
    url: str
    headers_text: str = ""
    body_text: str = ""


_CURL_IGNORED_NO_ARG = frozenset(
    {
        "-i",
        "--include",
        "-s",
        "--silent",
        "-S",
        "--show-error",
        "-v",
        "--verbose",
        "-L",
        "--location",
        "--compressed",
        "-k",
        "--insecure",
        "-f",
        "--fail",
        "-g",
        "--globoff",
        "--http1.1",
        "--http2",
        "-4",
        "--ipv4",
        "-6",
        "--ipv6",
    }
)
_CURL_FORBIDDEN_FLAGS = frozenset(
    {
        "-F",
        "--form",
        "--form-string",
        "-T",
        "--upload-file",
        "-o",
        "--output",
        "-O",
        "--remote-name",
        "-K",
        "--config",
        "-x",
        "--proxy",
        "--socks4",
        "--socks5",
        "--unix-socket",
        "--resolve",
        "--connect-to",
        "--interface",
        "-b",
        "--cookie",
        "-c",
        "--cookie-jar",
        "-D",
        "--dump-header",
        "-E",
        "--cert",
        "--key",
        "--cacert",
        "--netrc",
        "--netrc-file",
    }
)


def looks_like_curl(raw: str) -> bool:
    """Returns True when text starts like a pasted `curl ...` command."""
    cleaned = raw.strip()
    if cleaned.startswith("$ "):
        cleaned = cleaned[2:].lstrip()
    low = cleaned.lower()
    return low.startswith(("curl ", "curl\t", "curl\n", "curl.exe "))


_ESCAPES = {"n": "\n", "t": "\t", "r": "\r", "a": "\a", "b": "\b", "e": "\x1b", "f": "\f", "v": "\v", "\\": "\\", "'": "'", '"': '"', "?": "?"}
_ESCAPE_RE = re.compile(r"\\(?:x([0-9a-fA-F]{1,2})|u([0-9a-fA-F]{1,4})|U([0-9a-fA-F]{1,8})|(.))", re.DOTALL)


def _unescaped(text: str) -> str:
    def one(m: re.Match[str]) -> str:
        code = m.group(1) or m.group(2) or m.group(3)
        if code:
            return chr(int(code, 16)) if int(code, 16) <= 0x10FFFF else ""
        return _ESCAPES.get(m.group(4), m.group(0))

    # Letters outside the first plane come as two halves.
    return _ESCAPE_RE.sub(one, text).encode("utf-16", "surrogatepass").decode("utf-16", "replace")


def _plain_quotes(line: str) -> str:
    """Browsers copy some texts as `$'…'`, which only some shells know. They become ordinary quotes."""
    out: list[str] = []
    i = 0
    quote_mark = ""
    while i < len(line):
        ch = line[i]
        if not quote_mark and line.startswith("$'", i):
            end = i + 2
            while end < len(line) and line[end] != "'":
                end += 2 if line[end] == "\\" else 1
            if end >= len(line):
                raise RequestValidationError("Could not parse curl quotes: No closing quotation")
            out.append(shlex.quote(_unescaped(line[i + 2 : end])))
            i = end + 1
            continue
        if ch == "\\" and quote_mark != "'" and i + 1 < len(line):
            # Within "…" a shell also takes the backslash off these two, and Python's reader does not.
            out.append(line[i + 1] if quote_mark and line[i + 1] in "$`" else line[i : i + 2])
            i += 2
            continue
        if ch in "'\"" and quote_mark in ("", ch):
            quote_mark = "" if quote_mark else ch
        out.append(ch)
        i += 1
    return "".join(out)


def _urlencoded(val: str) -> str:
    """The rules of `curl --data-urlencode`: `name=text`, `=text` or `text`. A file is refused before."""
    name, sign, text = val.partition("=")
    if not sign:
        if "@" in val:
            raise RequestValidationError("Reading request bodies from local files (@file) is not allowed.")
        return quote(val, safe="")
    return f"{name}={quote(text, safe='')}" if name else quote(text, safe="")


def parse_curl(raw: str) -> ParsedCurl:
    """Safely parses a pasted `curl` command with `shlex.split` (zero shell execution).

    Refuses file-reading/writing, proxy, credential, and socket-override flags.
    """
    if not raw or not raw.strip():
        raise RequestValidationError("Paste a curl command to import or run.")
    if len(raw.encode("utf-8")) > MAX_REQUEST_BODY:
        raise RequestValidationError(f"curl command exceeds {MAX_REQUEST_BODY} bytes.")
    if "\x00" in raw:
        raise RequestValidationError("curl command contains invalid null bytes.")

    cleaned = raw.strip()
    if cleaned.startswith("$ "):
        cleaned = cleaned[2:].lstrip()
    # Join shell line continuations (`\` followed by newline).
    cleaned = re.sub(r"\\\r?\n", " ", cleaned)

    cleaned = _plain_quotes(cleaned)

    try:
        tokens = shlex.split(cleaned, posix=True)
    except ValueError as exc:
        raise RequestValidationError(f"Could not parse curl quotes: {exc}") from exc
    if not tokens:
        raise RequestValidationError("Paste a curl command to import or run.")

    idx = 0
    if tokens[0].lower() in ("curl", "curl.exe"):
        idx = 1

    explicit_method = ""
    force_get = False
    is_head = False
    url = ""
    headers: list[str] = []
    data_parts: list[str] = []
    is_json_flag = False
    is_form = False
    end_of_opts = False

    def need_arg(flag: str) -> str:
        nonlocal idx
        if idx >= len(tokens):
            raise RequestValidationError(f"curl flag '{flag}' is missing its value.")
        val = tokens[idx]
        idx += 1
        return val

    while idx < len(tokens):
        tok = tokens[idx]
        idx += 1

        if end_of_opts:
            if not url:
                url = tok
            continue
        if tok == "--":
            end_of_opts = True
            continue
        if not tok.startswith("-") or tok == "-":
            if not url:
                url = tok
            continue

        # Handle `--flag=value` syntax cleanly.
        flag = tok
        attached: str | None = None
        if tok.startswith("--") and "=" in tok:
            flag, attached = tok.split("=", 1)

        if flag in ("-u", "--user"):
            raise RequestValidationError("Basic credentials (-u) in pasted curl are refused; avoid storing secrets.")
        if flag in _CURL_FORBIDDEN_FLAGS:
            raise RequestValidationError(f"Refused unsafe curl flag '{flag}' (file, proxy, or socket override).")
        if flag in _CURL_IGNORED_NO_ARG:
            continue

        # Short combined flags like -sSLi or -XPOST
        if flag.startswith("-X") and len(flag) > 2:
            explicit_method = flag[2:]
            continue
        if flag in ("-X", "--request"):
            explicit_method = attached if attached is not None else need_arg(flag)
            continue
        if flag in ("-I", "--head"):
            is_head = True
            continue
        if flag in ("-G", "--get"):
            force_get = True
            continue
        if flag == "--url":
            url = attached if attached is not None else need_arg(flag)
            continue
        if flag in ("-H", "--header"):
            val = attached if attached is not None else need_arg(flag)
            if val.startswith("@"):
                raise RequestValidationError("Reading headers from local files (@file) is not allowed.")
            # Browsers copy it along, but nothing here unpacks the answer.
            if val.split(":", 1)[0].strip().lower() != "accept-encoding":
                headers.append(val)
            continue
        if flag in ("-A", "--user-agent"):
            val = attached if attached is not None else need_arg(flag)
            headers.append(f"User-Agent: {val}")
            continue
        if flag in ("-e", "--referer"):
            val = attached if attached is not None else need_arg(flag)
            headers.append(f"Referer: {val}")
            continue
        if flag in ("-d", "--data", "--data-raw", "--data-binary", "--data-ascii", "--data-urlencode", "--json"):
            val = attached if attached is not None else need_arg(flag)
            if flag != "--data-raw" and val.startswith("@"):
                raise RequestValidationError("Reading request bodies from local files (@file) is not allowed.")
            if flag == "--json":
                is_json_flag = True
            else:
                is_form = True
            if flag == "--data-urlencode":
                val = _urlencoded(val)
            data_parts.append(val)
            continue
        if flag in ("-m", "--max-time", "--connect-timeout"):
            if attached is None:
                need_arg(flag)
            continue
        # Cluster of safe single-letter boolean flags such as -sSL or -iL
        if len(flag) > 2 and flag.startswith("-") and not flag.startswith("--"):
            if all(f"-{ch}" in _CURL_IGNORED_NO_ARG for ch in flag[1:]):
                continue
        raise RequestValidationError(f"Unsupported curl flag '{flag}'.")

    if not url:
        raise RequestValidationError("No http:// or https:// URL found in curl command.")

    if is_json_flag:
        lower_hdrs = {h.split(":", 1)[0].strip().lower() for h in headers if ":" in h}
        if "content-type" not in lower_hdrs:
            headers.append("Content-Type: application/json")
        if "accept" not in lower_hdrs:
            headers.append("Accept: application/json")

    if is_form and not is_json_flag and not force_get and not any(h.split(":", 1)[0].strip().lower() == "content-type" for h in headers):
        # What curl sends when nothing else is asked for, also for a JSON text.
        headers.append("Content-Type: application/x-www-form-urlencoded")

    body_text = ""
    if data_parts:
        if force_get:
            sep = "&" if "?" in url else "?"
            url = f"{url}{sep}{'&'.join(data_parts)}"
        else:
            body_text = "&".join(data_parts) if len(data_parts) > 1 else data_parts[0]

    if explicit_method:
        method = normalize_method(explicit_method)
    elif force_get:
        method = "GET"
    elif is_head:
        method = "HEAD"
    elif data_parts:
        method = "POST"
    else:
        method = "GET"

    headers_text = "\n".join(headers)
    # Validate parsed headers & body early so malformed commands fail clearly.
    parse_headers(headers_text)
    validate_body(body_text, method)
    return ParsedCurl(method=method, url=url.strip(), headers_text=headers_text, body_text=body_text)
