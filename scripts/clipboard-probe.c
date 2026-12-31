// Checks the clipboard of Linux against other programs, on a desktop that scripts/test-clipboard-linux.py starts for this. It answers one
// command a line, so that the script decides what is copied when. Never run it on a desktop that someone uses.
#include "../src/platform/linux/board.h"
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>
#include <xcb/xcb.h>

void vein_clip_watch(uint32_t on);
uint32_t vein_clip_access(void);
uint32_t vein_clip_take(void);
uint64_t vein_clip_get(uint32_t which, uint8_t *out, size_t room);
uint64_t vein_clip_save_image(const uint8_t *s, size_t n, const uint8_t *t, size_t m);
int32_t vein_copy(const uint8_t *s, size_t n);
int32_t vein_clip_put_files(const uint8_t *s, size_t n);
int32_t vein_clip_put_image(const uint8_t *s, size_t n);
uint64_t vein_copied_files(uint8_t *out, size_t room);
uint64_t vein_clip_read_secret(uint8_t *out, size_t room);
int32_t vein_wake_fd(void);
void vein_paste(uint32_t back);
uint32_t vein_next(void);

static uint8_t room[1 << 20];
static void show(const char *what, uint64_t n) {
    printf("%s ", what);
    for (uint64_t i = 0; i < n && i < 400; i++) { if (room[i] == '\n') printf("|"); else putchar(room[i]); }
    printf(" (%llu)\n", (unsigned long long)n);
}

// A program that takes the clipboard of X11 and never answers.
static int deaf(void) {
    xcb_connection_t *x = xcb_connect(NULL, NULL);
    if (xcb_connection_has_error(x)) return 1;
    xcb_window_t w = xcb_generate_id(x), root = xcb_setup_roots_iterator(xcb_get_setup(x)).data->root;
    xcb_create_window(x, 0, w, root, 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY, 0, 0, NULL);
    xcb_intern_atom_reply_t *a = xcb_intern_atom_reply(x, xcb_intern_atom(x, 0, 9, "CLIPBOARD"), NULL);
    if (a) xcb_set_selection_owner(x, w, a->atom, XCB_CURRENT_TIME);
    xcb_flush(x);
    pause();
    return 0;
}

int main(int count, char **words) {
    if (count > 1 && !strcmp(words[1], "deaf")) return deaf();
    char line[4096];
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\n")] = 0;
        char *rest = strchr(line, ' ');
        if (rest) *rest++ = 0;
        else rest = line + strlen(line);
        size_t n = strlen(rest);
        for (char *c = rest; *c; c++) if (*c == '|') *c = '\n';
        const uint8_t *text = (const uint8_t *)rest;
        if (!strcmp(line, "access")) printf("access %u\n", vein_clip_access());
        else if (!strcmp(line, "watch")) { vein_clip_watch((uint32_t)atoi(rest)); printf("watch\n"); }
        else if (!strcmp(line, "take")) {
            // Waits for the next copy, as Vein's loop does.
            struct pollfd p = { .fd = vein_wake_fd(), .events = POLLIN };
            poll(&p, 1, atoi(rest));
            while (vein_next()) {}
            uint32_t kind = vein_clip_take();
            printf("kind %u app %.*s ", kind, (int)vein_clip_get(1, room, sizeof room), (char *)room);
            if (kind == 3) {
                static int count;
                char to[64];
                int len = snprintf(to, sizeof to, "took-%d.png", count++);
                uint64_t size = vein_clip_save_image((uint8_t *)to, (size_t)len, (uint8_t *)"t", 1);
                printf("picture %u x %u in %s\n", (unsigned)(size >> 32), (unsigned)size, to);
            } else show("text", kind ? vein_clip_get(0, room, sizeof room) : 0);
        } else if (!strcmp(line, "copy")) printf("copy %d\n", vein_copy(text, n));
        else if (!strcmp(line, "files")) printf("files %d\n", vein_clip_put_files(text, n));
        else if (!strcmp(line, "image")) printf("image %d\n", vein_clip_put_image(text, n));
        else if (!strcmp(line, "paste")) { vein_paste((uint32_t)atoi(rest)); printf("paste\n"); }
        else if (!strcmp(line, "copied")) show("copied", vein_copied_files(room, sizeof room));
        else if (!strcmp(line, "secret")) show("secret", vein_clip_read_secret(room, sizeof room));
        else if (!strcmp(line, "used")) {
            struct rusage r;
            getrusage(RUSAGE_SELF, &r);
            printf("used %ld us, %ld kB\n", (r.ru_utime.tv_sec + r.ru_stime.tv_sec) * 1000000L + r.ru_utime.tv_usec + r.ru_stime.tv_usec, r.ru_maxrss);
        }
        fflush(stdout);
    }
    return 0;
}
