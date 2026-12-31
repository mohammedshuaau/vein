// Separate readiness events keep a stalled client cancellable without a polling timer.
#include <winsock2.h>
#include <ws2tcpip.h>
#include "vein_win.h"
#include <bcrypt.h>
#include <process.h>

typedef SOCKET HookSocket;
typedef int HookLength;
#define HOOK_INVALID INVALID_SOCKET
#define hook_close closesocket
#define hook_time GetTickCount64

static WSAEVENT stop_event, incoming, readable;
static HANDLE receiver;

static int hook_hash(const char *text, uint8_t *digest) {
    BCRYPT_ALG_HANDLE algorithm;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0) return 0;
    NTSTATUS result = BCryptHash(algorithm, NULL, 0, (PUCHAR)text, 64, digest, 32);
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return result >= 0;
}

static int hook_prepare(SOCKET fd) {
    u_long on = 1;
    return SetHandleInformation((HANDLE)fd, HANDLE_FLAG_INHERIT, 0) && !ioctlsocket(fd, FIONBIO, &on);
}

static int hook_exclusive(SOCKET fd) {
    BOOL on = TRUE;
    return !setsockopt(fd, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&on, sizeof on);
}

static int hook_retry(void) {
    int code = WSAGetLastError();
    return code == WSAEWOULDBLOCK || code == WSAECONNRESET || code == WSAEINTR;
}

static int hook_wait(SOCKET fd, int timeout) {
    WSAEVENT ready = timeout < 0 ? incoming : readable;
    long mask = timeout < 0 ? FD_ACCEPT : FD_READ | FD_CLOSE;
    WSAEVENT events[] = {stop_event, ready};
    if (!WSAResetEvent(ready) || WSAEventSelect(fd, ready, mask)) return 0;
    DWORD status = WSAWaitForMultipleEvents(2, events, FALSE, timeout < 0 ? WSA_INFINITE : (DWORD)timeout, FALSE);
    if (status == WSA_WAIT_EVENT_0) return -1;
    WSANETWORKEVENTS result = {0};
    return status == WSA_WAIT_EVENT_0 + 1 && !WSAEnumNetworkEvents(fd, ready, &result) && (result.lNetworkEvents & mask);
}

static SOCKET hook_socket(void) { return WSASocketW(AF_INET, SOCK_STREAM, 0, NULL, 0, WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT); }
static SOCKET hook_accept(SOCKET fd, struct sockaddr *peer, int *size) { return accept(fd, peer, size); }

static void hook_reply(SOCKET fd, const char *text, int size) { (void)send(fd, text, size, 0); }

#include "../webhook.h"

static unsigned __stdcall serve_webhook(void *unused) {
    (void)unused;
    receive_webhook();
    return 0;
}

static void release_webhook(void) {
    if (incoming) WSACloseEvent(incoming);
    if (readable) WSACloseEvent(readable);
    if (stop_event) WSACloseEvent(stop_event);
    closesocket(listener);
    WSACleanup();
}

int32_t vein_watch_webhook(const uint8_t *pin, size_t length, uint32_t identifier) {
    if (receiver) {
        WSASetEvent(stop_event);
        WaitForSingleObject(receiver, INFINITE);
        CloseHandle(receiver);
        receiver = NULL;
        release_webhook();
    }
    if (!identifier) return 1;
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data)) return 0;
    if (!bind_webhook(pin, length, identifier)) { WSACleanup(); return 0; }
    stop_event = WSACreateEvent();
    incoming = WSACreateEvent();
    readable = WSACreateEvent();
    if (stop_event && incoming && readable) receiver = (HANDLE)_beginthreadex(NULL, 0, serve_webhook, NULL, 0, NULL);
    if (receiver) return 1;
    release_webhook();
    return 0;
}
