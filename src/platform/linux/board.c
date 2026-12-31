// What the clipboard of Wayland and of X11 have in common: names of kinds, bytes that grow up to a limit, and waiting with an end.
#include "board.h"
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/random.h>
#include <time.h>
#include <unistd.h>

static const struct { const char *name; int as; } kKinds[] = {
    { "x-kde-passwordManagerHint", AS_SECRET }, { "text/uri-list", AS_FILES }, { "text/plain;charset=utf-8", AS_TEXT }, { "UTF8_STRING", AS_TEXT },
    { "text/plain", AS_PLAIN }, { "image/png", AS_PNG },
};

int board_kind(const char *name, size_t n) {
    for (size_t i = 0; i < sizeof kKinds / sizeof *kKinds; i++)
        if (strlen(kKinds[i].name) == n && !strncasecmp(kKinds[i].name, name, n)) return kKinds[i].as;
    const char *mark = board_own_mark();
    return strlen(mark) == n && !memcmp(mark, name, n) ? AS_OWN : AS_COUNT;
}

static char g_mark[48];
static void make_mark(void) {
    uint64_t odd = 0;
    if (getrandom(&odd, sizeof odd, 0) != (ssize_t)sizeof odd) odd = (uint64_t)board_now();
    snprintf(g_mark, sizeof g_mark, "application/x-vein-%llx-%x", (unsigned long long)odd, (unsigned)getpid());
}

// A kind that only this running Vein offers, so that it knows its own copies again.
const char *board_own_mark(void) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, make_mark);
    return g_mark;
}

const Bytes *board_own_find(const Own *own, const char *name) {
    for (size_t i = 0; own && i < own->count; i++) if (!strcmp(own->names[i].name, name)) return &own->blobs[own->names[i].blob];
    return NULL;
}

void board_wipe(Bytes *b) {
    if (b->data) { explicit_bzero(b->data, b->len); free(b->data); }
    *b = (Bytes){ 0 };
}

void board_own_free(Own *own) {
    if (!own || own->shared-- > 0) return;
    for (int i = 0; i < OWN_BLOBS; i++) board_wipe(&own->blobs[i]);
    free(own);
}

int board_is_set(const char *name) { const char *v = getenv(name); return v && v[0]; }

char *board_text(const uint8_t *s, size_t n) {
    char *out = n > 0 && !memchr(s, 0, n) ? malloc(n + 1) : NULL;
    if (out) { memcpy(out, s, n); out[n] = 0; }
    return out;
}

// The room is always a power of two, so it can be told from the length.
static size_t room_for(size_t n) {
    size_t room = 4096;
    while (room < n) room *= 2;
    return room;
}

int board_add(Bytes *b, const void *data, size_t n, size_t max) {
    if (n > max || b->len > max - n) return 0;
    if (!b->data || b->len + n > room_for(b->len)) {
        uint8_t *more = malloc(room_for(b->len + n));
        if (!more) return 0;
        if (b->data) { memcpy(more, b->data, b->len); explicit_bzero(b->data, b->len); free(b->data); }
        b->data = more;
    }
    if (n) memcpy(b->data + b->len, data, n);
    b->len += n;
    return 1;
}

int64_t board_now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static int wait_for(int fd, short events, int64_t end, int calls) {
    for (;;) {
        int64_t left = end - board_now();
        struct pollfd p[2] = { { .fd = fd, .events = events }, { .fd = calls ? board_wake_fd() : -1, .events = POLLIN } };
        int n = left > 0 ? poll(p, 2, (int)left) : 0;
        if (n == 0 || (n < 0 && errno != EINTR)) return 0;
        if (n > 0 && p[1].revents && board_called()) return 0;
        if (n > 0 && p[0].revents) return 1;
    }
}

int board_wait(int fd, short events, int64_t end) { return wait_for(fd, events, end, 0); }
int board_poll(int fd, short events, int64_t end) { return wait_for(fd, events, end, 1); }

static int digit(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

// Names of files can be any bytes. One that is no text would spoil the whole list.
static int is_utf8(const uint8_t *s, size_t n) {
    for (size_t i = 0; i < n;) {
        size_t more = s[i] < 0x80 ? 0 : s[i] >= 0xc2 && s[i] < 0xe0 ? 1 : s[i] >= 0xe0 && s[i] < 0xf0 ? 2 : s[i] >= 0xf0 && s[i] < 0xf5 ? 3 : 9;
        if (more == 9 || i + more >= n) return 0;
        // Longer spellings than needed, halves of pairs, and numbers past the last letter.
        if ((s[i] == 0xe0 && s[i + 1] < 0xa0) || (s[i] == 0xed && s[i + 1] > 0x9f) || (s[i] == 0xf0 && s[i + 1] < 0x90) || (s[i] == 0xf4 && s[i + 1] > 0x8f)) return 0;
        for (size_t k = 1; k <= more; k++) if ((s[i + k] & 0xc0) != 0x80) return 0;
        i += more + 1;
    }
    return 1;
}

// The files of this computer in a list of addresses, one path a line. Anything else in the list is left out.
Bytes board_paths(const Bytes *list) {
    Bytes out = { 0 };
    char path[4097];
    for (size_t at = 0; at < list->len;) {
        const char *line = (const char *)list->data + at;
        const char *stop = memchr(line, '\n', list->len - at);
        size_t n = stop ? (size_t)(stop - line) : list->len - at;
        at += n + 1;
        if (n && line[n - 1] == '\r') n--;
        size_t from = n > 7 && !strncasecmp(line, "file://", 7) ? 7 : 0;
        if (from && n > 17 && !strncasecmp(line + 7, "localhost/", 10)) from = 16;
        if (!from || line[from] != '/') continue;
        size_t len = 0;
        int ok = 1;
        for (size_t i = from; i < n && ok; i++) {
            int c = (unsigned char)line[i];
            if (c == '%') {
                int a = i + 2 < n ? digit(line[i + 1]) : -1, b = i + 2 < n ? digit(line[i + 2]) : -1;
                ok = a >= 0 && b >= 0;
                c = a * 16 + b;
                i += 2;
            }
            // A path is shown and kept as one line.
            if (ok) ok = c >= 32 && c != 127 && len + 1 < sizeof path;
            if (ok) path[len++] = (char)c;
        }
        if (!ok || !len || !is_utf8((const uint8_t *)path, len)) continue;
        path[len++] = '\n';
        if (!board_add(&out, path, len, BOARD_TEXT_MAX)) break;
    }
    if (out.len) out.len--;
    return out;
}
