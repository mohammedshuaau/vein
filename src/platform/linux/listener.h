// One blocking descriptor per opt-in subscription. Only the serial worker starts and joins listeners.
#pragma once
#include "vein_linux.h"
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <unistd.h>

typedef struct {
    int changes, stop;
    uint32_t event;
    pthread_t thread;
    int running;
    int (*filter)(int);
} VeinListener;

static void *listen_events(void *value) {
    VeinListener *listener = value;
    struct pollfd wait[] = {{listener->stop, POLLIN, 0}, {listener->changes, POLLIN, 0}};
    for (;;) {
        int result = poll(wait, 2, -1);
        if (result < 0 && errno == EINTR) continue;
        if (result < 0 || wait[0].revents) break;
        if (wait[1].revents & (POLLERR | POLLHUP | POLLNVAL)) {
            vein_post(listener->event);
            // More happened than there was room for. That is said once by reading, and then it goes on.
            int why = 0;
            socklen_t size = sizeof why;
            if (listener->filter && !(wait[1].revents & (POLLHUP | POLLNVAL)) && getsockopt(listener->changes, SOL_SOCKET, SO_ERROR, &why, &size) == 0 && why == ENOBUFS) continue;
            break;
        }
        if (!(wait[1].revents & POLLIN)) continue;
        if (!listener->filter) { vein_post(listener->event); break; }
        if (listener->filter(listener->changes)) vein_post(listener->event);
    }
    return NULL;
}

static void end_listener(VeinListener *listener) {
    if (!listener->running) return;
    while (eventfd_write(listener->stop, 1) < 0 && errno == EINTR) {}
    pthread_join(listener->thread, NULL);
    close(listener->changes);
    close(listener->stop);
    listener->running = 0;
}

static int start_listener(VeinListener *listener, int changes, uint32_t event, int (*filter)(int)) {
    listener->filter = filter;
    listener->changes = changes;
    listener->event = event;
    listener->stop = eventfd(0, EFD_CLOEXEC);
    if (listener->stop < 0 || pthread_create(&listener->thread, NULL, listen_events, listener)) {
        if (listener->stop >= 0) close(listener->stop);
        close(changes);
        return 0;
    }
    listener->running = 1;
    return 1;
}
