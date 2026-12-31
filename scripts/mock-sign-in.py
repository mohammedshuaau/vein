#!/usr/bin/env python3
"""A sign-in service for tests, on this computer only. Prints its address, then answers until it is stopped.

It speaks the device flow of OAuth 2.0 (RFC 8628). The first two questions for the token are answered with "wait" and "slower", as if someone
were typing. The first token is too old at once, so that the next use has to renew it, which works once for each renewing token.
"""
import json
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs

asked = 0
renewing = {"renew-1"}


class SignIn(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_POST(self):
        global asked
        sent = {k: v[0] for k, v in parse_qs(self.rfile.read(int(self.headers.get("Content-Length") or 0)).decode()).items()}
        code, body = 400, {"error": "invalid_request"}
        if self.headers.get("Content-Type") != "application/x-www-form-urlencoded" or sent.get("client_id") != "vein-test":
            pass
        elif self.path == "/code" and sent.get("scope") == "read list":
            asked = 0
            code, body = 200, {"device_code": "d&=1", "user_code": "WXYZ-12", "verification_uri": "https://example.org/device", "expires_in": 600, "interval": 1}
        elif self.path == "/token" and sent.get("device_code") == "d&=1" and sent.get("grant_type") == "urn:ietf:params:oauth:grant-type:device_code":
            asked += 1
            if asked == 1:
                body = {"error": "authorization_pending"}
            elif asked == 2:
                body = {"error": "slow_down"}
            else:
                code, body = 200, {"access_token": "secret-first", "refresh_token": "renew-1", "expires_in": 5}
        elif self.path == "/token" and sent.get("grant_type") == "refresh_token":
            if sent.get("refresh_token") in renewing:
                renewing.clear()
                code, body = 200, {"access_token": "secret-second", "expires_in": 3600}
            else:
                body = {"error": "invalid_grant"}
        said = json.dumps(body).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(said)))
        self.end_headers()
        self.wfile.write(said)


server = ThreadingHTTPServer(("127.0.0.1", 0), SignIn)
print(f"http://127.0.0.1:{server.server_address[1]}", flush=True)
server.serve_forever()
