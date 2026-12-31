// Waking a computer over the network, and where Vein's own program is.
#import <Foundation/Foundation.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <mach-o/dyld.h>
#include <net/if.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

enum { CARD_BYTES = 6, CALL_BYTES = 6 + 16 * CARD_BYTES, WAKE_PORT = 9 };

// Six times 255, then the card's address sixteen times: what a sleeping network card listens for.
static int send_call(int fd, const uint8_t *card, struct in_addr to, uint16_t port) {
    uint8_t call[CALL_BYTES];
    memset(call, 0xff, 6);
    for (int i = 0; i < 16; i++) memcpy(call + 6 + i * CARD_BYTES, card, CARD_BYTES);
    struct sockaddr_in at = { .sin_len = sizeof at, .sin_family = AF_INET, .sin_port = htons(port), .sin_addr = to };
    return sendto(fd, call, sizeof call, 0, (struct sockaddr *)&at, sizeof at) == CALL_BYTES;
}

int32_t vein_wake_card(const uint8_t *card, uint64_t len) {
    if (!card || len != CARD_BYTES) return 0;
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return 0;
    int on = 1;
    struct ifaddrs *all = NULL;
    int32_t sent = 0;
    if (setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &on, sizeof on) == 0 && getifaddrs(&all) == 0) {
        // Each network by its own address, because the general one goes out on only one of them.
        for (struct ifaddrs *i = all; i; i = i->ifa_next) {
            if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !i->ifa_broadaddr) continue;
            if (!(i->ifa_flags & IFF_UP) || !(i->ifa_flags & IFF_BROADCAST)) continue;
            sent += send_call(fd, card, ((struct sockaddr_in *)(void *)i->ifa_broadaddr)->sin_addr, WAKE_PORT);
        }
        freeifaddrs(all);
    }
    close(fd);
    return sent;
}

uint64_t vein_own_program(uint8_t *out, uint64_t cap) {
    char path[4096], real[PATH_MAX];
    uint32_t room = sizeof path;
    if (_NSGetExecutablePath(path, &room) != 0 || !realpath(path, real)) return 0;
    uint64_t len = strlen(real);
    if (out && len <= cap) memcpy(out, real, len);
    return len;
}
