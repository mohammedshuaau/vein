// Checks the call that wakes a computer, on this computer only. SOURCE is the file of the system to check.
#include <sys/socket.h>
// A Mac, on which this also runs, has no such flag.
#ifndef SOCK_CLOEXEC
#define SOCK_CLOEXEC 0
#endif
#include SOURCE
#include <stdio.h>

#define CHECK(ok, what) do { if (!(ok)) { printf("FAIL %s\n", what); return 1; } printf("ok   %s\n", what); } while (0)

int main(void) {
    int ear = socket(AF_INET, SOCK_DGRAM, 0), mouth = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in at = { .sin_family = AF_INET };
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t len = sizeof at;
    struct timeval wait = { .tv_sec = 2 };
    if (bind(ear, (struct sockaddr *)&at, sizeof at) || getsockname(ear, (struct sockaddr *)&at, &len)) return 2;
    setsockopt(ear, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
    const uint8_t card[6] = { 0xa4, 0x83, 0xe7, 0x12, 0x34, 0x56 };
    CHECK(send_call(mouth, card, at.sin_addr, ntohs(at.sin_port)), "the call is sent");
    uint8_t got[200];
    CHECK(recv(ear, got, sizeof got, 0) == 102, "it is 102 bytes long");
    int good = 1;
    for (int i = 0; i < 6; i++) good &= got[i] == 0xff;
    for (int i = 0; i < 96; i++) good &= got[6 + i] == card[i % 6];
    CHECK(good, "it is six times 255 and the address sixteen times");
    CHECK(vein_wake_card(card, 5) == 0 && vein_wake_card(NULL, 6) == 0, "a wrong address is not sent");
    uint8_t path[4096];
    uint64_t n = vein_own_program(path, sizeof path);
#ifdef OTHER_SYSTEM
    CHECK(n == 0, "without the files of its own system it finds nothing");
#else
    CHECK(n > 5 && n < sizeof path && memcmp(path + n - 5, "probe", 5) == 0, "it finds its own program");
#endif
    CHECK(vein_own_program(path, 0) == n, "it tells the length it needs");
    return 0;
}
