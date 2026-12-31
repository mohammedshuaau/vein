// The open windows, and the app in front, under X11 with `wmctrl` and `xdotool`. Moving windows and reading menus is not built here, and Wayland allows neither.
#include "vein_linux.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static int is_hex_id(const char *s, size_t n) {
    if (n < 3 || n > 20 || s[0] != '0' || (s[1] != 'x' && s[1] != 'X')) return 0;
    for (size_t i = 2; i < n; i++) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return 0;
    }
    return 1;
}

int32_t vein_window_place(uint32_t action) { (void)action; return 0; }

int32_t vein_window_place_rect(uint32_t x_bp, uint32_t y_bp, uint32_t w_bp, uint32_t h_bp, uint32_t gap_px) {
    (void)x_bp; (void)y_bp; (void)w_bp; (void)h_bp; (void)gap_px;
    return 0;
}

uint64_t vein_list_windows(uint8_t *out, uint64_t cap) {
    // Xwayland knows only some of the windows, and names an old one as the one in front.
    if (getenv("WAYLAND_DISPLAY") || !getenv("DISPLAY")) return 0;
    char raw[16384];
    Ask a = { .out = raw, .room = sizeof raw, .limit_ms = 2000 };
    if (vein_ask((char *[]){ "wmctrl", "-l", NULL }, &a) != 0) return 0;
    // A last line that did not fit would name another window.
    char *last = a.got + 1 == sizeof raw ? strrchr(raw, '\n') : NULL;
    if (last) last[1] = 0;
    char fmt[16384]; size_t flen = 0;
    char *line = raw;
    while (*line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        char id[32] = {0};
        if (sscanf(line, "%31s", id) == 1 && is_hex_id(id, strlen(id))) {
            // wmctrl -l columns: <id> <desk> <host> <title...>
            char *p = line; int cols = 0;
            while (*p && cols < 3) {
                while (*p && *p != ' ') p++;
                while (*p == ' ') p++;
                cols++;
            }
            if (*p) {
                int n = snprintf(fmt + flen, sizeof(fmt) - flen, "%s\tWindow\t%s\n", id, p);
                if (n > 0 && flen + (size_t)n < sizeof(fmt)) flen += (size_t)n;
            }
        }
        if (!nl) break;
        line = nl + 1;
    }
    if (out && cap > 0 && flen > 0) memcpy(out, fmt, flen < cap ? flen : (size_t)cap);
    return (uint64_t)flen;
}

int32_t vein_focus_window(const uint8_t *wid, uint64_t len) {
    if (!wid || len < 3 || len > 20) return 0;
    char id[24]; memcpy(id, wid, (size_t)len); id[len] = '\0';
    if (!is_hex_id(id, (size_t)len)) return 0;
    Ask a = { .limit_ms = 2000 };
    return vein_ask((char *[]){ "wmctrl", "-i", "-a", id, NULL }, &a) == 0;
}

uint64_t vein_list_menus(uint8_t *out, uint64_t cap) { (void)out; (void)cap; return 0; }

int32_t vein_click_menu(const uint8_t *path, uint64_t len) { (void)path; (void)len; return 0; }

// The name of the program, its file, and how its window calls itself. A question mark stands for a program that cannot be told.
uint64_t vein_front_app(uint8_t *out, uint64_t cap) {
    char path[2048], class[300] = "", line[4600];
    unsigned long window;
    int known = vein_front_program(path, sizeof path, &window);
    if (!window) return 0;
    vein_window_class(window, class, sizeof class);
    if (!known && !strcasecmp(class, "vein")) return 0;
    const char *name = known ? strrchr(path, '/') : NULL;
    int n = snprintf(line, sizeof line, "%s\t%s\t%s", !known ? "?" : name ? name + 1 : path, known ? path : "", class);
    if (n <= 0 || (size_t)n >= sizeof line) return 0;
    if (out && cap > 0) memcpy(out, line, (size_t)n < cap ? (size_t)n : (size_t)cap);
    return (uint64_t)n;
}
