// Wait for cancellation and socket readability together, even during a partial request.
#pragma once
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>

typedef int HookSocket;
typedef socklen_t HookLength;
#define HOOK_INVALID (-1)
#define hook_close close

static pthread_t receiver;
static int stop_pipe[2];
static int running;

static uint64_t hook_time(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static int hook_retry(void) {
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR || errno == ECONNABORTED;
}

static int hook_wait(int fd, int timeout) {
    struct pollfd wait[] = {{stop_pipe[0], POLLIN, 0}, {fd, POLLIN, 0}};
    int result;
    do { result = poll(wait, 2, timeout); } while (result < 0 && errno == EINTR);
    if (wait[0].revents) return -1;
    return result > 0 && (wait[1].revents & POLLIN);
}

static int hook_prepare(int fd) {
    return !fcntl(fd, F_SETFD, FD_CLOEXEC) && !fcntl(fd, F_SETFL, O_NONBLOCK) && suppress_sigpipe(fd);
}

static int hook_exclusive(int fd) {
    // Allow immediate rearm after TIME_WAIT. Never enable SO_REUSEPORT.
    int on = 1;
    return !setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
}

#include "webhook.h"

static void *serve_webhook(void *unused) {
    (void)unused;
    receive_webhook();
    return NULL;
}

static int register_webhook(const uint8_t *pin, size_t length, uint32_t id) {
    if (running) {
        // Said and not only closed, because another program could still hold the other end.
        ssize_t told = write(stop_pipe[1], "x", 1);
        (void)told;
        close(stop_pipe[1]);
        pthread_join(receiver, NULL);
        close(stop_pipe[0]);
        close(listener);
        running = 0;
    }
    if (!id) return 1;
    if (!bind_webhook(pin, length, id)) return 0;
    if (hook_pipe(stop_pipe)) { close(listener); return 0; }
    if (fcntl(stop_pipe[0], F_SETFD, FD_CLOEXEC) || fcntl(stop_pipe[1], F_SETFD, FD_CLOEXEC) ||
        pthread_create(&receiver, NULL, serve_webhook, NULL)) {
        close(stop_pipe[0]);
        close(stop_pipe[1]);
        close(listener);
        return 0;
    }
    running = 1;
    return 1;
}
