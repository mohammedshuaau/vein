"""Exercise the local adapter using fresh senders and no persistent credentials."""
from pathlib import Path
import runpy
import socket
import subprocess
import sys

sender = runpy.run_path(str(Path(__file__).resolve().parents[1] / "examples/automations/webhook.py"))
address = ("127.0.0.1", 49183)


def exchange(message):
    with socket.create_connection(address, timeout=3) as client:
        client.sendall(message)
        return client.recv(128).split()[1]


def check(worker):
    def command(value):
        worker.stdin.write(value + "\n")
        worker.stdin.flush()
        return worker.stdout.readline().strip()

    token, fingerprint = sender["new_sender"]()
    assert command("invalid") == "failed"
    assert command(fingerprint) == "armed", "Loopback port 49183 unavailable"
    request = (b"POST /review HTTP/1.1\r\nHost: 127.0.0.1:49183\r\nContent-Length: 0\r\n"
               b"Authorization: Bearer " + token.encode() + b"\r\n\r\n")
    assert not sender["request_review"](sender["new_sender"]()[0])
    for old, new in [(b"POST", b"GET"), (b"/review", b"/other"), (b"127.0.0.1", b"example.org"),
                     (b"Bearer", b"Basic"), (b"Length: 0", b"Length: 1"), (b"Host", b"Ho\0st"),
                     (b"Host", b"Origin: null\r\nHost"), (b"Host", b"Transfer-Encoding: chunked\r\nHost"),
                     (b"Host", b"Content-Length: 0\r\nHost"), (b"Host", b"Accept: " + b"x" * 4000 + b"\r\nHost")]:
        assert exchange(request.replace(old, new)) == b"403"
    assert exchange(request + b"body") == b"403"
    assert exchange(b"POST") == b"403"
    assert sender["request_review"](token)
    assert command("") == str(0x20000000 | 2)
    assert command(fingerprint.upper()) == "armed"
    with socket.create_connection(address, timeout=3) as client:
        client.sendall(b"POST")
        assert command("") == "0"
    fresh, other = sender["new_sender"]()
    assert command(other) == "armed"
    assert not sender["request_review"](token)
    assert sender["request_review"](fresh)
    assert command("") == str(0x20000000 | 4)
    with socket.socket() as client:
        client.settimeout(1)
        assert client.connect_ex(address) != 0


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Run with Python assertions enabled")
    with subprocess.Popen([sys.argv[1]], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as process:
        try:
            check(process)
        finally:
            process.stdin.close()
            process.wait(timeout=5)
        assert process.returncode == 0
    print("Webhook passed: refused invalid requests, timeout, delivery, stop, rotation and rearm")
