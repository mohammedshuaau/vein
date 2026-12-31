// A small queue of events, and a pipe that wakes the main loop.
#import "vein_mac.h"

#include <fcntl.h>
#include <os/lock.h>
#include <unistd.h>

static os_unfair_lock g_lock = OS_UNFAIR_LOCK_INIT;
static uint32_t g_queue[64];
static uint32_t g_len;
static int g_pipe[2] = {-1, -1};

// A panel takes the keyboard when it is shown.
uint32_t vein_take_front(void) { return 1; }

// The Mac draws symbols by their names.
int32_t vein_symbol_font(void) { return -1; }

// Blood draws the pictures of apps and files here.
uint64_t vein_app_picture(const uint8_t *target, size_t n, uint32_t side, uint8_t *out, size_t room) {
    (void)target; (void)n; (void)side; (void)out; (void)room;
    return 0;
}

// A program takes its shortcut itself here.
int32_t vein_desk_shortcut(const uint8_t *keys, size_t n) { (void)keys; (void)n; return -2; }

int32_t vein_wake_fd(void) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        if (pipe(g_pipe) != 0) { g_pipe[0] = g_pipe[1] = -1; return; }
        for (int i = 0; i < 2; i++) {
            fcntl(g_pipe[i], F_SETFL, O_NONBLOCK);
            fcntl(g_pipe[i], F_SETFD, FD_CLOEXEC);
        }
    });
    return g_pipe[0];
}

void vein_post(uint32_t event) {
    os_unfair_lock_lock(&g_lock);
    bool have = false;
    for (uint32_t i = 0; i < g_len; i++) have = have || g_queue[i] == event;
    if (!have && g_len < 64) g_queue[g_len++] = event;
    os_unfair_lock_unlock(&g_lock);
    if (g_pipe[1] >= 0) { ssize_t n = write(g_pipe[1], "x", 1); (void)n; }
}

// The next event, or 0. Empties the pipe first, so a post after this always wakes the app again.
uint32_t vein_next(void) {
    char junk[64];
    while (g_pipe[0] >= 0 && read(g_pipe[0], junk, sizeof junk) > 0) {}
    os_unfair_lock_lock(&g_lock);
    uint32_t event = 0;
    if (g_len > 0) {
        event = g_queue[0];
        g_len--;
        memmove(g_queue, g_queue + 1, g_len * sizeof g_queue[0]);
    }
    os_unfair_lock_unlock(&g_lock);
    return event;
}
