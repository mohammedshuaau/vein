"""Pair a local sender for one review. The token lives only in this process."""
import hashlib
import http.client
import secrets


def new_sender():
    token = secrets.token_hex(32)
    return token, hashlib.sha256(token.encode("ascii")).hexdigest()


def request_review(token):
    connection = http.client.HTTPConnection("127.0.0.1", 49183, timeout=3)
    try:
        connection.putrequest("POST", "/review", skip_accept_encoding=True)
        connection.putheader("Content-Length", "0")
        connection.putheader("Authorization", "Bearer " + token)
        connection.endheaders()
        return connection.getresponse().status == 202
    finally:
        connection.close()


if __name__ == "__main__":
    secret, fingerprint = new_sender()
    print("Public sender fingerprint")
    print(fingerprint)
    input("Arm Watch Local Webhook in Vein with this fingerprint, then press Enter here. ")
    try:
        accepted = request_review(secret)
    except (OSError, http.client.HTTPException):
        raise SystemExit("No response. Check the watch and start again with a new fingerprint.") from None
    if not accepted:
        raise SystemExit("Review declined. Check the watch and start again with a new fingerprint.")
    print("Accepted. Open Automations in Vein to review.")
