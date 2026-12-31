// The clipboard on Linux. One thread talks to the desktop (board.h) and sleeps until something is copied, pasted or asked. What other
// programs copied is read into memory at once and waits there, because its owner may be gone a moment later.
#include "board.h"
#include "../test_store.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { IMAGES_WAITING = 4, TRIES = 5, NAME = 256 };
enum { NOT_KNOWN = 0, MAY = 2, NOT_HERE = 4 };

// One question to the thread. It frees what nobody waits for any more.
typedef struct Wanted { struct Wanted *next; Own *put; int as; size_t max; Bytes got; int ok, done, left; } Wanted;
typedef struct { uint32_t kind; Bytes data; char app[NAME], before[NAME]; } Copy;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_bell = PTHREAD_COND_INITIALIZER, g_answered;
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static int g_wake[2] = { -1, -1 }, g_running;
// Only for the thread that talks to the desktop.
static int g_again;
// Behind the lock.
static Wanted *g_asks;
static int g_want, g_access;
static Copy g_new;
static Bytes g_images[IMAGES_WAITING];
static size_t g_image_count;
// Only for the thread that reads the history.
static Copy g_taken;

static void copy_wipe(Copy *c) { board_wipe(&c->data); memset(c, 0, sizeof *c); }

// A copy that is not kept: marked as private, too large, or of an unknown kind. It is told without anything of it, because the one before is not what was copied last
// any more.
enum { COPY_UNKEPT = 4 };

static void hand_on(Copy *c) {
    pthread_mutex_lock(&g_lock);
    int keep = g_want;
    if (keep) { copy_wipe(&g_new); g_new = *c; }
    pthread_mutex_unlock(&g_lock);
    if (keep) vein_post(EV_CLIP);
    else copy_wipe(c);
}

// Reads what was just copied. The marks of password managers are looked at first, and nothing is read behind them.
static void take_in(const Board *b) {
    g_again = 0;
    uint32_t kinds = b->kinds();
    // Vein's own wish ended the question. The copy is still there and is read afterwards.
    if (!kinds) g_again = board_called();
    if (g_again) return;
    Copy c = { 0 };
    if (!kinds || HAS(kinds, AS_SECRET)) { c.kind = COPY_UNKEPT; hand_on(&c); return; }
    if (HAS(kinds, AS_OWN)) return;
    snprintf(c.app, NAME, "%s", b->front());
    snprintf(c.before, NAME, "%s", b->left());
    if (HAS(kinds, AS_FILES)) {
        Bytes list;
        if (b->read(AS_FILES, BOARD_TEXT_MAX, &list)) { c.data = board_paths(&list); board_wipe(&list); }
        if (c.data.len) c.kind = 2;
    }
    if (!c.kind && (HAS(kinds, AS_TEXT) || HAS(kinds, AS_PLAIN))) {
        board_wipe(&c.data);
        if (b->read(HAS(kinds, AS_TEXT) ? AS_TEXT : AS_PLAIN, BOARD_TEXT_MAX, &c.data) && c.data.len) c.kind = 1;
    } else if (!c.kind && HAS(kinds, AS_PNG)) {
        if (b->read(AS_PNG, BOARD_IMAGE_MAX, &c.data) && c.data.len > 33 && !memcmp(c.data.data, "\x89PNG\r\n\x1a\n", 8)) c.kind = 3;
    }
    // Something newer came meanwhile, perhaps with a mark that these kinds did not have. It gets its own turn.
    int newer = b->newer();
    // Vein's own wish came first. The copy is still there and is read afterwards.
    g_again = !c.kind && board_called();
    if (newer || g_again) { copy_wipe(&c); return; }
    if (!c.kind) { copy_wipe(&c); c.kind = COPY_UNKEPT; }
    hand_on(&c);
}

static const Board *open_board(void) {
    if (board_is_set("WAYLAND_DISPLAY") && board_wayland.open()) return &board_wayland;
    if (board_is_set("DISPLAY") && board_x11.open()) return &board_x11;
    return NULL;
}

static void answer(const Board *b, Wanted *a) {
    // Looking does not start Xwayland, which GNOME does only when a program wants it.
    if (a->as == ASK_LOOK) a->ok = b || (board_is_set("WAYLAND_DISPLAY") && board_wayland_can()) || board_is_set("DISPLAY");
    else if (a->as == ASK_PUT) { if (b) a->ok = b->put(a->put); else board_own_free(a->put); a->put = NULL; }
    else if (b) a->ok = HAS(b->kinds(), a->as) && b->read(a->as, a->max, &a->got);
    pthread_mutex_lock(&g_lock);
    a->done = 1;
    int nobody = a->left;
    pthread_cond_broadcast(&g_answered);
    pthread_mutex_unlock(&g_lock);
    if (nobody) { board_wipe(&a->got); free(a); }
}

static void *work(void *unused) {
    (void)unused;
    const Board *b = NULL;
    int watching = 0, lost = 0;
    for (;;) {
        char junk[64];
        while (read(g_wake[0], junk, sizeof junk) > 0) {}
        pthread_mutex_lock(&g_lock);
        while (!b && !g_want && !g_asks) pthread_cond_wait(&g_bell, &g_lock);
        Wanted *a = g_asks;
        if (a) g_asks = a->next;
        int want = g_want;
        pthread_mutex_unlock(&g_lock);
        if (!b && (want || (a && a->as != ASK_LOOK))) { b = open_board(); watching = 0; }
        if (b && want != watching) { b->watch(want); watching = want; }
        if (a) { answer(b, a); continue; }
        if (b && watching && (b->changed() || g_again)) { take_in(b); lost = 0; continue; }
        if (b) {
            if (b->pump(g_wake[0])) continue;
            b->close();
            b = NULL;
        }
        if (want && ++lost <= TRIES) { struct timespec pause = { .tv_sec = 1 }; nanosleep(&pause, NULL); continue; }
        if (!want) continue;
        fprintf(stderr, "vein: this desktop does not show its clipboard, so the history has stopped\n");
        pthread_mutex_lock(&g_lock);
        g_want = 0;
        g_access = NOT_HERE;
        pthread_mutex_unlock(&g_lock);
        // Vein finds nothing to take then, asks why, and says so.
        vein_post(EV_CLIP);
        lost = 0;
    }
    return NULL;
}

int board_wake_fd(void) { return g_wake[0]; }

int board_called(void) {
    char junk[64];
    pthread_mutex_lock(&g_lock);
    int waits = g_asks != NULL;
    // A ring that was answered already. It rings only behind the lock, so none is lost here.
    if (!waits) while (read(g_wake[0], junk, sizeof junk) > 0) {}
    pthread_mutex_unlock(&g_lock);
    return waits;
}

static void start(void) {
    if (pipe2(g_wake, O_CLOEXEC | O_NONBLOCK) != 0) return;
    pthread_condattr_t clock;
    pthread_condattr_init(&clock);
    pthread_condattr_setclock(&clock, CLOCK_MONOTONIC);
    pthread_cond_init(&g_answered, &clock);
    pthread_condattr_destroy(&clock);
    // Signals are for the rest of Vein. A program that ends while it pastes would otherwise end Vein as well.
    sigset_t all, before;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &before);
    pthread_t thread;
    g_running = pthread_create(&thread, NULL, work, NULL) == 0;
    if (g_running) pthread_detach(thread);
    pthread_sigmask(SIG_SETMASK, &before, NULL);
}

static void ring(void) {
    pthread_cond_signal(&g_bell);
    ssize_t n = write(g_wake[1], "x", 1);
    (void)n;
}

// Waits for the answer, but not for ever: the desktop may hang. Takes `put` over.
int board_ask(int as, Own *put, size_t max, Bytes *got) {
    pthread_once(&g_once, start);
    Wanted *a = g_running ? calloc(1, sizeof *a) : NULL;
    if (!a) { board_own_free(put); return 0; }
    a->as = as;
    a->put = put;
    a->max = max;
    int64_t end = board_now() + BOARD_WAIT + 500;
    struct timespec until = { .tv_sec = end / 1000, .tv_nsec = end % 1000 * 1000000 };
    pthread_mutex_lock(&g_lock);
    Wanted **last = &g_asks;
    while (*last) last = &(*last)->next;
    *last = a;
    ring();
    int late = 0;
    while (!a->done && !late) late = pthread_cond_timedwait(&g_answered, &g_lock, &until) == ETIMEDOUT;
    int done = a->done, ok = done && a->ok, waits = 0;
    if (!done) {
        // Still in the line: it is taken out, so that it does not happen after Vein said that it did not.
        for (Wanted **p = &g_asks; *p; p = &(*p)->next) if (*p == a) { *p = a->next; waits = 1; break; }
        if (!waits) a->left = 1;
    }
    pthread_mutex_unlock(&g_lock);
    if (waits) { board_own_free(a->put); free(a); }
    if (!done) return -1;
    if (ok && got) *got = a->got;
    else board_wipe(&a->got);
    free(a);
    return ok;
}

void vein_clip_watch(uint32_t on) {
    if (vein_test_mode()) return;
    pthread_once(&g_once, start);
    pthread_mutex_lock(&g_lock);
    g_want = on ? 1 : 0;
    // Turning it on again asks this desktop again.
    if (on) g_access = NOT_KNOWN;
    if (!on) copy_wipe(&g_new);
    ring();
    pthread_mutex_unlock(&g_lock);
}

// 2 when copies can be seen, 4 when this desktop does not show them to any program.
uint32_t vein_clip_access(void) {
    if (vein_test_mode()) return MAY;
    pthread_mutex_lock(&g_lock);
    int known = g_access;
    pthread_mutex_unlock(&g_lock);
    if (known != NOT_KNOWN) return (uint32_t)known;
    int can = board_ask(ASK_LOOK, NULL, 0, NULL);
    // No answer is no reason to hide it.
    if (can < 0) return MAY;
    known = can ? MAY : NOT_HERE;
    pthread_mutex_lock(&g_lock);
    g_access = known;
    pthread_mutex_unlock(&g_lock);
    return (uint32_t)known;
}

// 0 when there is nothing to keep, 1 text, 2 files (one path per line), 3 an image.
uint32_t vein_clip_take(void) {
    copy_wipe(&g_taken);
    pthread_mutex_lock(&g_lock);
    g_taken = g_new;
    memset(&g_new, 0, sizeof g_new);
    if (g_taken.kind == 3) {
        // Every picture here has a job waiting for it, so a full list refuses the new one.
        if (g_image_count < IMAGES_WAITING) { g_images[g_image_count++] = g_taken.data; g_taken.data = (Bytes){ 0 }; }
        else { copy_wipe(&g_taken); g_taken.kind = COPY_UNKEPT; }
    }
    pthread_mutex_unlock(&g_lock);
    return g_taken.kind;
}

uint64_t vein_clip_get(uint32_t which, uint8_t *out, size_t room) {
    const void *from = which == 0 ? (void *)g_taken.data.data : which == 1 || which == 2 ? g_taken.app : g_taken.before;
    size_t len = which == 0 ? g_taken.data.len : strlen(from);
    if (out && len && room >= len) memcpy(out, from, len);
    return len;
}

static int write_new(const char *path, const Bytes *b) {
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return 0;
    size_t at = 0;
    while (at < b->len) {
        ssize_t n = write(fd, b->data + at, b->len - at);
        if (n > 0) at += (size_t)n;
        else if (errno != EINTR) break;
    }
    if (close(fd) == 0 && at == b->len) return 1;
    unlink(path);
    return 0;
}

static uint32_t number(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

// Writes the picture that was read as it is. The small one for the list is made by Vein itself (src/shots/png_read.blood).
uint64_t vein_clip_save_image(const uint8_t *s, size_t n, const uint8_t *t, size_t m) {
    (void)t;
    Bytes image = { 0 };
    pthread_mutex_lock(&g_lock);
    // Without a name the newest is let go of, otherwise the oldest is next.
    if (g_image_count > 0) {
        size_t at = n && m ? 0 : g_image_count - 1;
        image = g_images[at];
        memmove(g_images + at, g_images + at + 1, (--g_image_count - at) * sizeof *g_images);
    }
    pthread_mutex_unlock(&g_lock);
    char *path = n && m ? board_text(s, n) : NULL;
    uint64_t size = 0;
    if (path && image.len > 33 && write_new(path, &image)) size = (uint64_t)number(image.data + 16) << 32 | number(image.data + 20);
    free(path);
    board_wipe(&image);
    return size;
}

// Pictures are decoded by Vein itself, because Linux has no code for it that is always there.
uint64_t vein_clip_picture(const uint8_t *s, size_t n, uint32_t side, uint8_t *out, size_t room) { (void)s; (void)n; (void)side; (void)out; (void)room; return 0; }

// The files on the clipboard now, one path a line. The history is not touched.
uint64_t vein_copied_files(uint8_t *out, size_t room) {
    Bytes list = { 0 };
    if (vein_test_mode() || board_ask(AS_FILES, NULL, BOARD_TEXT_MAX, &list) != 1) return 0;
    Bytes paths = board_paths(&list);
    uint64_t len = paths.len;
    if (out && len && room >= len) memcpy(out, paths.data, len);
    board_wipe(&list);
    board_wipe(&paths);
    return len;
}

uint64_t vein_clip_read_secret(uint8_t *out, size_t room) {
    enum { SECRET_MAX = 8192 };
    if (vein_test_mode()) return vein_test_board(out, room);
    Bytes text = { 0 };
    if (board_ask(AS_TEXT, NULL, SECRET_MAX, &text) != 1 && board_ask(AS_PLAIN, NULL, SECRET_MAX, &text) != 1) return 0;
    size_t len = text.len;
    while (len && (text.data[len - 1] == '\n' || text.data[len - 1] == '\r')) len--;
    if (out && len && room >= len) memcpy(out, text.data, len);
    board_wipe(&text);
    return len;
}
