// Waking a computer over the network, and where Vein's own program is.
#include <winsock2.h>
#include <ws2tcpip.h>
#include "vein_win.h"
#include <iphlpapi.h>
#include <stdlib.h>
#include <string.h>

enum { CARD_BYTES = 6, CALL_BYTES = 6 + 16 * CARD_BYTES, WAKE_PORT = 9 };

// Sent from one address of this computer to everyone on its network.
static int send_call(const uint8_t *card, struct sockaddr_in from) {
    char call[CALL_BYTES];
    memset(call, 0xff, 6);
    for (int i = 0; i < 16; i++) memcpy(call + 6 + i * CARD_BYTES, card, CARD_BYTES);
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return 0;
    BOOL on = TRUE;
    from.sin_port = 0;
    struct sockaddr_in to = { 0 };
    to.sin_family = AF_INET;
    to.sin_port = htons(WAKE_PORT);
    to.sin_addr.s_addr = INADDR_BROADCAST;
    int ok = setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char *)&on, sizeof on) == 0
        && bind(s, (struct sockaddr *)&from, sizeof from) == 0
        && sendto(s, call, CALL_BYTES, 0, (struct sockaddr *)&to, sizeof to) == CALL_BYTES;
    closesocket(s);
    return ok;
}

int32_t vein_wake_card(const uint8_t *card, uint64_t len) {
    if (!card || len != CARD_BYTES) return 0;
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return 0;
    ULONG room = 32768, flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    IP_ADAPTER_ADDRESSES *all = malloc(room);
    ULONG got = all ? GetAdaptersAddresses(AF_INET, flags, NULL, all, &room) : ERROR_OUTOFMEMORY;
    if (got == ERROR_BUFFER_OVERFLOW) {
        free(all);
        all = malloc(room);
        got = all ? GetAdaptersAddresses(AF_INET, flags, NULL, all, &room) : ERROR_OUTOFMEMORY;
    }
    int32_t sent = 0;
    if (got == NO_ERROR) for (IP_ADAPTER_ADDRESSES *a = all; a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        for (IP_ADAPTER_UNICAST_ADDRESS *u = a->FirstUnicastAddress; u; u = u->Next) sent += send_call(card, *(struct sockaddr_in *)(void *)u->Address.lpSockaddr);
    }
    free(all);
    WSACleanup();
    return sent;
}

uint64_t vein_own_program(uint8_t *out, uint64_t cap) {
    WCHAR wide[4096];
    DWORD n = GetModuleFileNameW(NULL, wide, 4096);
    if (n == 0 || n >= 4096) return 0;
    int len = WideCharToMultiByte(CP_UTF8, 0, wide, (int)n, NULL, 0, NULL, NULL);
    if (len <= 0) return 0;
    if (out && (uint64_t)len <= cap) WideCharToMultiByte(CP_UTF8, 0, wide, (int)n, (char *)out, len, NULL, NULL);
    return (uint64_t)len;
}
