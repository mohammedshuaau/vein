// The clipboard of this session, spoken to directly: through Wayland (board_wayland.c) or X11 (board_x11.c). Only the thread in
// clipboard.c calls these, so nothing here needs a lock.
#pragma once
#include "vein_linux.h"

enum { BOARD_TEXT_MAX = 500 * 1024, BOARD_IMAGE_MAX = 40 * 1024 * 1024, BOARD_WAIT = 3000 };

// What a copy can be read as. A copy usually has several.
// Plain text without a charset is the second choice.
enum { AS_SECRET, AS_OWN, AS_FILES, AS_TEXT, AS_PLAIN, AS_PNG, AS_COUNT };
#define HAS(kinds, as) (((kinds) >> (as)) & 1u)

typedef struct { uint8_t *data; size_t len; } Bytes;

// What Vein itself puts on the clipboard: each name of a kind with the bytes that answer to it.
enum { OWN_NAMES = 6, OWN_BLOBS = 3 };
typedef struct {
    struct { const char *name; uint8_t blob; } names[OWN_NAMES];
    size_t count;
    Bytes blobs[OWN_BLOBS];
    // How many more hold it. Whoever is done with it calls board_own_free.
    int shared;
} Own;

typedef struct {
    // 1 when the clipboard can be used here. Gives up after BOARD_WAIT.
    int (*open)(void);
    void (*close)(void);
    // Whether to be told about copies of others.
    void (*watch)(int on);
    // Waits until something happens, also on `extra`, and handles it. 0 when the connection is gone.
    int (*pump)(int extra);
    // Whether something was copied by another program since the last call.
    int (*changed)(void);
    // The same without forgetting it: what was read meanwhile may belong to another copy than its marks.
    int (*newer)(void);
    // What is on the clipboard now can be read as these (bits of AS_).
    uint32_t (*kinds)(void);
    int (*read)(int as, size_t max, Bytes *out);
    // Puts something on the clipboard. Takes `own` over, also when it fails.
    int (*put)(Own *own);
    // The app that was in front at the last copy, or empty text where the system does not tell.
    const char *(*front)(void);
    // The app that was in front a moment ago, for a copy that is followed at once by a switch to another app.
    const char *(*left)(void);
} Board;

extern const Board board_wayland, board_x11;

// Whether this Wayland session lets a program like Vein see the clipboard.
int board_wayland_can(void);

// The kind that a name stands for, or AS_COUNT.
int board_kind(const char *name, size_t n);
const char *board_own_mark(void);
const Bytes *board_own_find(const Own *own, const char *name);
void board_own_free(Own *own);
void board_wipe(Bytes *b);
// Adds to `b`, up to `max`. 0 when it does not fit.
int board_add(Bytes *b, const void *data, size_t n, size_t max);
int64_t board_now(void);
// Waits for one of `events` on `fd` until `end`.
int board_wait(int fd, short events, int64_t end);
// The same for what another program may never finish. Gives up as soon as Vein itself wants something from the clipboard.
int board_poll(int fd, short events, int64_t end);
// The end of a pipe that wakes the thread, and whether somebody really waits.
int board_wake_fd(void);
int board_called(void);
// The bytes with a zero at their end, or NULL when they have one inside.
char *board_text(const uint8_t *s, size_t n);
int board_is_set(const char *name);
// The paths in a list of addresses, one a line.
Bytes board_paths(const Bytes *list);

// Asks the thread of clipboard.c, from any other. ASK_PUT takes `put` over, ASK_LOOK says whether the clipboard can be seen, an AS_ reads it.
enum { ASK_PUT = -1, ASK_LOOK = -2 };
// 1 done, 0 not possible, -1 no answer in time. What had begun by then can still happen.
int board_ask(int as, Own *put, size_t max, Bytes *got);
