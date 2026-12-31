// Pressing paste in the app in front, under X11 only. Wayland lets no program press keys in another.
#include "vein_linux.h"
#include "../test_store.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int is_wayland(void) {
    const char *wd = getenv("WAYLAND_DISPLAY");
    return wd && wd[0] != '\0';
}

uint32_t vein_can_paste(uint32_t ask) {
    if (vein_test_mode()) return 0;
    (void)ask;
    if (is_wayland()) return 0;
    const char *disp = getenv("DISPLAY");
    return disp && disp[0] && vein_has("xdotool") ? 1 : 0;
}

// What xdotool answers to one question about a window, as a number, or 0.
static unsigned long told(const char *question, const char *window) {
    char text[32];
    Ask a = { .out = text, .room = sizeof text, .limit_ms = 1000 };
    char *argv[] = { "xdotool", (char *)question, (char *)window, NULL };
    return vein_ask(argv, &a) == 0 ? strtoul(text, NULL, 10) : 0;
}

static unsigned long active_window(void) { return told("getactivewindow", NULL); }

static int is_own(unsigned long window) {
    char id[24];
    snprintf(id, sizeof id, "%lu", window);
    return told("getwindowpid", id) == (unsigned long)getpid();
}

unsigned long vein_free_window(void) {
    if (is_wayland()) return 0;
    for (int i = 0; i < 40; i++) {
        unsigned long to = active_window();
        if (to && !is_own(to)) return to;
        usleep(30000);
    }
    return 0;
}

static void press(char *const argv[], int limit_ms) {
    Ask a = { .limit_ms = limit_ms };
    vein_ask(argv, &a);
}

// On a thread of its own: Vein's window has to be gone first, and Vein goes on meanwhile, also to give away what is pasted.
static void *paste_there(void *with) {
    uint32_t steps = (uint32_t)(uintptr_t)with;
    unsigned long to = vein_free_window();
    usleep(60000);
    if (!to || active_window() != to) return NULL;
    press((char *[]){ "xdotool", "key", "--clearmodifiers", "ctrl+v", NULL }, 3000);
    if (steps == 0) return NULL;
    usleep(35000);
    if (active_window() != to) return NULL;
    char count[16];
    snprintf(count, sizeof(count), "%u", steps);
    // It waits 12 ms for each key when nobody says otherwise. Ended in the middle, it could leave the key pressed, so there is far more time than it needs.
    press((char *[]){ "xdotool", "key", "--delay", "2", "--repeat", count, "Left", NULL }, 3000 + (int)steps * 20);
    return NULL;
}

void vein_paste(uint32_t back) {
    if (vein_test_mode() || is_wayland()) return;
    pthread_t thread;
    if (pthread_create(&thread, NULL, paste_there, (void *)(uintptr_t)(back > 400 ? 400 : back)) == 0) pthread_detach(thread);
}
