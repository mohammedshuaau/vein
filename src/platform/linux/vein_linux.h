// Shared header for the Linux native layer. Every exported function is listed in src/platform/native.blood.
#pragma once
// Asks the system headers for everything they have. This file has to come first.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { EV_TOGGLE = 1, EV_SETTINGS = 2, EV_QUIT = 3, EV_WORK = 4, EV_RECORDED = 5, EV_LOOK = 6, EV_OPEN = 7, EV_CLIP = 8, EV_FOCUS = 9,
    EV_CLOCK = 11, EV_COLOUR = 12, EV_FRONT = 13, EV_MENU = 14, EV_EXPAND = 15, EV_SPOKEN = 16 };

void vein_post(uint32_t event);
int32_t vein_spawn_argv(char *const argv[]);

// One question to a helper program. `input` goes to it, and what it says comes back in `out`, closed with a zero. `complained` tells whether it wrote
// about trouble. The answer is what the program ended with, or -1 when it did not start, did not end in time, or was stopped.
// `over` is for work that can take minutes: it is asked twice a second whether to give up, and the program ends with Vein.
typedef struct {
    char *out;
    size_t room, got;
    const uint8_t *input;
    size_t sent;
    int limit_ms, complained;
    int (*over)(void);
} Ask;
int vein_ask(char *const argv[], Ask *a);

// After an update the file of a program that still runs has no name any more, and Linux says so behind it. The new one is where it was.
static inline void vein_plain_program(char *path) {
    static const char gone[] = " (deleted)";
    size_t len = strlen(path), cut = sizeof gone - 1;
    if (len > cut && strcmp(path + len - cut, gone) == 0) path[len - cut] = 0;
}

// The program that is in front under X11: its file and window. 0 under Wayland, which tells no program.
int vein_front_program(char *path, size_t room, unsigned long *window);
// The window in front under X11 once Vein's own is gone, or 0. Waits for a moment.
unsigned long vein_free_window(void);
// Whether a program is on the search path.
int vein_has(const char *program);
int vein_window_class(unsigned long window, char *out, size_t room);
