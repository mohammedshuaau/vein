// Lets scripts/test-parts-linux.py talk to the native parts for Linux: the shortcut of the desktop, pictures of apps, the blur, passwords and dictation.
// It reads one order a line, with a tab between its words, and answers each with one line.
#include "../src/platform/linux/bus.h"
#include "../src/platform/linux/vein_linux.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <xcb/xcb.h>

uint32_t vein_next(void);
uint32_t vein_media_stop(uint32_t how);
uint32_t vein_glass(uint32_t kind, uint32_t dark, float height, float radius, uint32_t animate);
uint64_t vein_app_picture(const uint8_t *target, size_t n, uint32_t side, uint8_t *out, size_t room);
uint64_t vein_ask_secret(const uint8_t *title, size_t tn, const uint8_t *words, size_t wn, uint8_t *out, uint64_t room);
int32_t vein_dictate(uint32_t how, const uint8_t *language, size_t n);
uint64_t vein_spoken_words(uint8_t *out, uint64_t room);
int32_t vein_desk_shortcut(const uint8_t *keys, size_t n);
int32_t vein_drag_out(uint32_t kind, const uint8_t *data, size_t n);
int32_t vein_expand_watch(const uint8_t *words, size_t n, uint32_t ask);
uint64_t vein_expand_found(uint8_t *out, uint64_t room);
int32_t vein_erase(uint32_t count);
uint64_t vein_browser_tabs(const uint8_t *path, size_t n, uint8_t *out, uint64_t room);

#define T(s) (const uint8_t *)(s), strlen(s)
static double seconds(clockid_t which) { struct timespec t; clock_gettime(which, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }

// A window as Blood makes it, or one without a channel for how solid it is.
static void window(int clear, const char *name) {
    static xcb_connection_t *x;
    if (!x) x = xcb_connect(NULL, NULL);
    xcb_screen_t *s = xcb_setup_roots_iterator(xcb_get_setup(x)).data;
    xcb_visualid_t visual = s->root_visual;
    for (xcb_depth_iterator_t d = xcb_screen_allowed_depths_iterator(s); d.rem; xcb_depth_next(&d)) if (d.data->depth == 32) visual = clear ? xcb_depth_visuals_iterator(d.data).data->visual_id : visual;
    uint32_t map = xcb_generate_id(x), values[] = { 0, 0, map };
    xcb_create_colormap(x, XCB_COLORMAP_ALLOC_NONE, map, s->root, visual);
    xcb_window_t w = xcb_generate_id(x);
    xcb_create_window(x, clear ? 32 : XCB_COPY_FROM_PARENT, w, s->root, 0, 0, 200, 100, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, visual, XCB_CW_BACK_PIXEL | XCB_CW_BORDER_PIXEL | XCB_CW_COLORMAP, values);
    xcb_intern_atom_reply_t *a = xcb_intern_atom_reply(x, xcb_intern_atom(x, 0, 11, "_NET_WM_PID"), NULL);
    uint32_t pid = (uint32_t)getpid();
    xcb_change_property(x, XCB_PROP_MODE_REPLACE, w, a->atom, XCB_ATOM_CARDINAL, 32, 1, &pid);
    xcb_change_property(x, XCB_PROP_MODE_REPLACE, w, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 8, (uint32_t)strlen(name), name);
    free(a);
    xcb_map_window(x, w);
    xcb_flush(x);
    free(xcb_get_input_focus_reply(x, xcb_get_input_focus(x), NULL));
    printf("%u", w);
}

// Reads random bytes as if they had come over the bus. Only whether it stays inside them matters, which the checks of memory tell.
static void garble(unsigned rounds) {
    static const char *const shapes[] = { "ua{sv}", "a(sa{sv})", "v", "sss", "(((y)))", "aaaaas", "a{s", ")", "osta{sv}", "ynqiuxtdsogv" };
    srand(7);
    unsigned good = 0;
    for (unsigned i = 0; i < rounds; i++) {
        size_t n = (size_t)rand() % 80;
        uint8_t *data = malloc(n + 1);
        for (size_t k = 0; k < n; k++) data[k] = rand() % 3 ? (uint8_t)(rand() % 9) : (uint8_t)"vsa{}()ouy\xff"[rand() % 12];
        Look look = { .data = data, .end = n, .big = i & 1 };
        for (const char *s = shapes[i % 10]; s && *s;) s = look_past(&look, s, 0);
        good += !look.bad;
        free(data);
    }
    printf("%u", good);
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    static char line[70000];
    static uint8_t out[1024 * 1024 * 4];
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\n")] = 0;
        char *word[6] = { "", "", "", "", "", "" }, *rest = line;
        for (int i = 0; i < 6 && rest; i++) word[i] = strsep(&rest, "\t");
        const char *what = word[0];
        double began = seconds(CLOCK_MONOTONIC);
        if (!strcmp(what, "keys")) printf("%d", vein_desk_shortcut(T(word[1])));
        else if (!strcmp(what, "events")) {
            int count[20] = { 0 };
            usleep((useconds_t)atoi(word[1]) * 1000);
            for (uint32_t e; (e = vein_next());) if (e < 20) count[e]++;
            printf("toggle %d work %d spoken %d", count[EV_TOGGLE], count[EV_WORK], count[EV_SPOKEN]);
        } else if (!strcmp(what, "cpu")) { double c = seconds(CLOCK_PROCESS_CPUTIME_ID); usleep((useconds_t)atoi(word[1]) * 1000); printf("%.2f", (seconds(CLOCK_PROCESS_CPUTIME_ID) - c) * 1000); }
        else if (!strcmp(what, "picture")) {
            uint64_t size = vein_app_picture(T(word[1]), (uint32_t)atoi(word[2]), out, word[3][0] ? (size_t)atoi(word[3]) : sizeof out);
            uint32_t w = (uint32_t)(size >> 32), h = (uint32_t)size;
            const uint8_t *m = out + ((size_t)(h / 2) * w + w / 2) * 4;
            if (size) printf("%u %u %02x%02x%02x%02x %02x", w, h, m[0], m[1], m[2], m[3], out[3]); else printf("0");
        } else if (!strcmp(what, "secret")) {
            uint64_t n = vein_ask_secret(T(word[1]), T(word[2]), out, 9000);
            if (n == UINT64_MAX) printf("none"); else if (n == UINT64_MAX - 1) printf("no answer"); else { printf("%llu ", (unsigned long long)n); for (uint64_t i = 0; n <= 9000 && i < n; i++) putchar(out[i] == '\n' ? '|' : out[i]); }
        } else if (!strcmp(what, "dictate")) printf("%d", vein_dictate((uint32_t)atoi(word[1]), T(word[2])));
        else if (!strcmp(what, "words")) { uint64_t n = vein_spoken_words(out, sizeof out); for (uint64_t i = 0; i < n; i++) putchar(out[i] == '\n' ? '|' : out[i]); }
        else if (!strcmp(what, "quit")) printf("%u", vein_media_stop(4));
        else if (!strcmp(what, "window")) window(word[1][0] == '1', word[2]);
        else if (!strcmp(what, "glass")) printf("%u", vein_glass((uint32_t)atoi(word[1]), 1, (float)atof(word[2]), (float)atof(word[3]), 0));
        else if (!strcmp(what, "garble")) garble((unsigned)atoi(word[1]));
        else if (!strcmp(what, "cannot")) printf("%d %d %d %llu %llu", vein_drag_out(2, T("x")), vein_expand_watch(T("abc"), 1), vein_erase(3),
            (unsigned long long)vein_expand_found(out, 9), (unsigned long long)vein_browser_tabs(T("/usr/bin/firefox"), out, 9));
        printf("\t%.0f\n", (seconds(CLOCK_MONOTONIC) - began) * 1000);
        fflush(stdout);
    }
    return 0;
}
