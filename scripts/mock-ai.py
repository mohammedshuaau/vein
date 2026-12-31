"""An OpenAI-compatible provider for tests, on this computer only. Prints its address, then answers until it is stopped.

It accepts only the made-up key of the walkthrough, so a request that lost or changed its key fails.
"""
import json
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

KEY = "Bearer vein-test-secret-token-9999"
CODE = ("blood", "simd", "search", "fast", "index")
BREAD = ("bread", "flour", "sourdough", "recipe")


def vector(text):
    low = text.lower()
    return [float(any(w in low for w in CODE)), float(any(w in low for w in BREAD)), 0.1]


class Provider(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def answer(self, body, status=200):
        raw = json.dumps(body).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(raw)))
        self.end_headers()
        self.wfile.write(raw)

    def stream(self, text, request):
        """In pieces, and with the count of tokens only when it is asked for, as real ones do."""
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.end_headers()
        events = [{"choices": [{"delta": {"content": text[i:i + 9]}}]} for i in range(0, len(text), 9)]
        events.append({"choices": [{"delta": {}, "finish_reason": "stop"}]})
        if request.get("stream_options", {}).get("include_usage"):
            events.append({"choices": [], "usage": {"prompt_tokens": 12, "completion_tokens": 8}})
        for event in events:
            self.wfile.write(f"data: {json.dumps(event)}\n\n".encode())
            self.wfile.flush()
        self.wfile.write(b"data: [DONE]\n\n")

    def allowed(self):
        if self.headers.get("Authorization") == KEY:
            return True
        self.answer({"error": {"message": "wrong key"}}, 401)
        return False

    def do_GET(self):
        if self.allowed():
            self.answer({"data": [{"id": "mock-llama"}, {"id": "mock-coder"}]})

    def do_POST(self):
        request = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        if not self.allowed():
            return
        if self.path.endswith("/embeddings"):
            texts = request["input"] if isinstance(request["input"], list) else [request["input"]]
            self.answer({"data": [{"index": i, "embedding": vector(t)} for i, t in enumerate(texts)]})
            return
        text = "## Mock answer\n\nMOCK_AI_OK, **from this computer**."
        if request.get("stream"):
            self.stream(text, request)
            return
        self.answer({"choices": [{"message": {"role": "assistant", "content": text}}], "usage": {"prompt_tokens": 12, "completion_tokens": 8}})


if __name__ == "__main__":
    server = ThreadingHTTPServer(("127.0.0.1", 0), Provider)
    print(f"http://127.0.0.1:{server.server_port}/v1", flush=True)
    server.serve_forever()
