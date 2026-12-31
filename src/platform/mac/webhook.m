// Loopback review requests use the system digest implementation.
#import "vein_mac.h"
#import <CommonCrypto/CommonDigest.h>
#include <sys/socket.h>
#include <unistd.h>

static int hook_hash(const char *text, uint8_t *digest) {
    return CC_SHA256(text, 64, digest) != NULL;
}

static int hook_socket(void) { return socket(AF_INET, SOCK_STREAM, 0); }
static int hook_accept(int fd, struct sockaddr *peer, socklen_t *size) { return accept(fd, peer, size); }
static int hook_pipe(int *ends) { return pipe(ends); }

static int suppress_sigpipe(int fd) {
    int on = 1;
    return !setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
}

static void hook_reply(int fd, const char *text, int size) {
    (void)send(fd, text, size, 0);
}

#include "../webhook_posix.h"

int32_t vein_watch_webhook(const uint8_t *pin, size_t length, uint32_t identifier) {
    return register_webhook(pin, length, identifier);
}
