"""A WebDAV server for tests, on this computer only, in memory. Prints its address, then answers until it is stopped.

It lets in only one made-up user, and answers like the usual servers: 207 with a list, 404 for a folder that is not there, 409 for a file without one.
"""
import base64
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import quote, unquote

LOGIN = "Basic " + base64.b64encode(b"vein:open \"sesame\" \\ 1").decode()
BASE = "/dav"
folders: set[str] = {BASE}
files: dict[str, bytes] = {}


class Dav(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *_):
        pass

    def answer(self, code: int, body: bytes = b""):
        self.send_response(code)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def place(self) -> str | None:
        """The path that is meant, or nothing when the user may not come in. The body is read first, so that the connection stays in order."""
        self.body = self.rfile.read(int(self.headers.get("Content-Length") or 0))
        if self.headers.get("Authorization") != LOGIN:
            self.answer(401)
            return None
        return unquote(self.path).rstrip("/")

    def do_PROPFIND(self):
        path = self.place()
        if path is None:
            return
        if path not in folders:
            return self.answer(404)
        names = [path + "/"] + [f for f in files if f.rsplit("/", 1)[0] == path]
        rows = "".join(f"<d:response><d:href>{quote(n)}</d:href><d:propstat><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>" for n in names)
        self.answer(207, f'<?xml version="1.0"?><d:multistatus xmlns:d="DAV:">{rows}</d:multistatus>'.encode())

    def do_MKCOL(self):
        path = self.place()
        if path is not None:
            known = path.rsplit("/", 1)[0] in folders
            if known:
                folders.add(path)
            self.answer(201 if known else 409)

    def do_GET(self):
        path = self.place()
        if path is not None:
            self.answer(200, files[path]) if path in files else self.answer(404)

    def do_PUT(self):
        path = self.place()
        if path is not None:
            known = path.rsplit("/", 1)[0] in folders
            if known:
                files[path] = self.body
            self.answer(201 if known else 409)

    def do_DELETE(self):
        path = self.place()
        if path is not None:
            self.answer(204 if files.pop(path, None) is not None else 404)


server = ThreadingHTTPServer(("127.0.0.1", 0), Dav)
print(f"http://127.0.0.1:{server.server_port}{BASE}", flush=True)
server.serve_forever()
