// The app in front under X11, by asking `xdotool`. Wayland tells no program, so there is no answer.
#include "vein_linux.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// It answers in a few milliseconds, or something is wrong.
static size_t ask_program(char *const argv[], char *out, size_t room) {
    Ask a = { .out = out, .room = room, .limit_ms = 400 };
    return vein_ask(argv, &a) == 0 ? a.got : 0;
}

// The file of the program that a window belongs to.
static int program_of(unsigned long window, char *path, size_t room) {
    char number[32], said[64], link[64];
    snprintf(number, sizeof number, "%lu", window);
    if (!ask_program((char *[]){ "xdotool", "getwindowpid", number, NULL }, said, sizeof said)) return 0;
    long pid = strtol(said, NULL, 10);
    if (pid <= 0 || pid == (long)getpid()) return 0;
    snprintf(link, sizeof link, "/proc/%ld/exe", pid);
    ssize_t n = readlink(link, path, room - 1);
    if (n <= 0) return 0;
    path[n] = 0;
    vein_plain_program(path);
    return 1;
}

// How a window calls itself. The only name of a program that guards itself, such as a password manager, or that runs in a box of its own.
int vein_window_class(unsigned long window, char *out, size_t room) {
    char number[32];
    snprintf(number, sizeof number, "%lu", window);
    size_t n = ask_program((char *[]){ "xdotool", "getwindowclassname", number, NULL }, out, room);
    while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\t')) out[--n] = 0;
    return n > 0;
}

int vein_front_program(char *path, size_t room, unsigned long *window) {
    if (window) *window = 0;
    char said[64];
    if (getenv("WAYLAND_DISPLAY") || !getenv("DISPLAY") || !ask_program((char *[]){ "xdotool", "getactivewindow", NULL }, said, sizeof said)) return 0;
    unsigned long front = strtoul(said, NULL, 10);
    if (window) *window = front;
    return front && program_of(front, path, room);
}

// One line, whatever is in it. The end of the text is where it no longer fits.
static void add_field(char *out, size_t room, const char *text) {
    size_t at = strlen(out);
    for (; *text && at + 3 < room; text++) {
        char c = *text, mark = c == '\\' ? '\\' : c == '\t' ? 't' : c == '\n' || c == '\r' ? 'n' : 0;
        if (mark) { out[at++] = '\\'; out[at++] = mark; } else out[at++] = c;
    }
    out[at] = 0;
}

uint64_t vein_moment(uint64_t ref, uint32_t parts, uint8_t *out, uint64_t cap) {
    if (getenv("WAYLAND_DISPLAY") || !getenv("DISPLAY")) return 0;
    char number[32], said[4096], line[12000] = "";
    if (ref == 0) {
        char *front[] = { "xdotool", "getactivewindow", NULL };
        if (!ask_program(front, said, sizeof said)) return 0;
        ref = strtoull(said, NULL, 10);
    }
    if (ref == 0) return 0;
    snprintf(number, sizeof number, "%llu", (unsigned long long)ref);
    if (parts & 1) {
        char program[2048];
        if (!program_of((unsigned long)ref, program, sizeof program)) return 0;
        const char *name = strrchr(program, '/');
        name = name ? name + 1 : program;
        strcpy(line, "app\t");
        for (int i = 0; i < 2; i++) { add_field(line, 9000, name); strcat(line, "\t"); }
        for (int i = 0; i < 2; i++) { add_field(line, 9000, program); strcat(line, "\t"); }
        strcat(line, number);
    }
    if (parts & 2) {
        char *title[] = { "xdotool", "getwindowname", number, NULL };
        size_t n = ask_program(title, said, 1024);
        while (n > 0 && said[n - 1] == '\n') said[--n] = 0;
        if (line[0]) strcat(line, "\n");
        strcat(line, "title\t");
        add_field(line, sizeof line, n ? said : "");
    }
    uint64_t need = strlen(line);
    if (out && cap >= need) memcpy(out, line, need);
    return need;
}

int32_t vein_moment_tab(uint64_t ref, uint32_t at, const uint8_t *title, uint64_t len) { (void)ref; (void)at; (void)title; (void)len; return -2; }
