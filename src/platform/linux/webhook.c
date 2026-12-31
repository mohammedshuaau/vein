// Use the kernel hash interface and fail closed if it is unavailable.
#include "vein_linux.h"
#include <fcntl.h>
#include <linux/if_alg.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

static int hook_hash(const char *text, uint8_t *digest) {
    struct sockaddr_alg address = {.salg_family = AF_ALG, .salg_type = "hash", .salg_name = "sha256"};
    int algorithm = socket(AF_ALG, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (algorithm < 0) return 0;
    int request = -1;
    if (!bind(algorithm, (struct sockaddr *)&address, sizeof address)) request = accept4(algorithm, NULL, NULL, SOCK_CLOEXEC);
    close(algorithm);
    if (request < 0) return 0;
    int ok = send(request, text, 64, MSG_NOSIGNAL) == 64 && read(request, digest, 32) == 32;
    close(request);
    return ok;
}

// Handles that a program started in the same moment would get as well are closed for it from the beginning.
static int hook_socket(void) { return socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0); }
static int hook_accept(int fd, struct sockaddr *peer, socklen_t *size) { return accept4(fd, peer, size, SOCK_CLOEXEC); }
static int hook_pipe(int *ends) { return pipe2(ends, O_CLOEXEC); }

static int suppress_sigpipe(int fd) { (void)fd; return 1; }
static void hook_reply(int fd, const char *text, int size) {
    (void)send(fd, text, size, MSG_NOSIGNAL);
}

#include "../webhook_posix.h"

int32_t vein_watch_webhook(const uint8_t *pin, size_t length, uint32_t identifier) {
    uint8_t digest[32];
    if (identifier && (length != 64 || !pin || !hook_hash((const char *)pin, digest))) return 0;
    return register_webhook(pin, length, identifier);
}
