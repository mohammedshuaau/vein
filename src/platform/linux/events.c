// The queue of events and the pipe that wakes the loop.
#include "vein_linux.h"
#include <fcntl.h>
#include <pthread.h>
#include <string.h>
#include <unistd.h>

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t g_queue[64];
static uint32_t g_len;
static int g_pipe[2] = {-1, -1};
static pthread_once_t g_once = PTHREAD_ONCE_INIT;

static void init_pipe(void) {
    if (pipe2(g_pipe, O_NONBLOCK | O_CLOEXEC) != 0) g_pipe[0] = g_pipe[1] = -1;
}

// The window manager gives a new window the keyboard.
uint32_t vein_take_front(void) { return 1; }

int32_t vein_wake_fd(void) {
    pthread_once(&g_once, init_pipe);
    return g_pipe[0];
}

void vein_post(uint32_t event) {
    pthread_once(&g_once, init_pipe);
    pthread_mutex_lock(&g_lock);
    int have = 0;
    for (uint32_t i = 0; i < g_len; i++) if (g_queue[i] == event) have = 1;
    if (!have && g_len < 64) g_queue[g_len++] = event;
    pthread_mutex_unlock(&g_lock);
    if (g_pipe[1] >= 0) { ssize_t n = write(g_pipe[1], "x", 1); (void)n; }
}

uint32_t vein_next(void) {
    char junk[64];
    while (g_pipe[0] >= 0 && read(g_pipe[0], junk, sizeof junk) > 0) {}
    pthread_mutex_lock(&g_lock);
    uint32_t ev = 0;
    if (g_len > 0) {
        ev = g_queue[0];
        g_len--;
        memmove(g_queue, g_queue + 1, g_len * sizeof g_queue[0]);
    }
    pthread_mutex_unlock(&g_lock);
    return ev;
}
