// Asks for a password in a window of the desktop, by its own programs: Blood cannot hide what is typed. The answer comes through a pipe, and nothing secret
// is ever in a command line. The best is pinentry, which GnuPG brings, because it guards the keyboard and its memory. Then zenity (GNOME) and kdialog (KDE).
#include "vein_linux.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

enum { WORDS_ROOM = 1024, SAID_ROOM = 32768, PATIENCE_MS = 300000, CANCELLED = 0, NOT_HERE = -1, GIVEN = 1 };
// Nobody answered: cancelled, too late, or Vein quits.
#define NO_ANSWER (UINT64_MAX - 1)

uint32_t vein_media_stop(uint32_t how);
static int is_over(void) { return vein_media_stop(2) != 0; }

static int digit(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

// A piece of text for a program, without signs that are none. A line is ended by a space unless `lines`, and cut between letters.
static void plain(const uint8_t *s, size_t n, int lines, char *out) {
    size_t at = 0;
    if (!s) n = 0;
    if (n >= WORDS_ROOM) { n = WORDS_ROOM - 1; while (n > 0 && (s[n] & 0xC0) == 0x80) n--; }
    for (size_t i = 0; i < n; i++) if (s[i]) out[at++] = s[i] >= 32 && s[i] != 127 ? (char)s[i] : lines && s[i] == '\n' ? '\n' : ' ';
    out[at] = 0;
}

static size_t add_line(char *to, size_t at, size_t room, const char *what, const char *words) {
    at += (size_t)snprintf(to + at, room - at, "%s", what);
    for (; *words && at + 5 < room; words++) {
        if (*words == '%' || *words == '\n') at += (size_t)snprintf(to + at, room - at, "%%%02X", *words); else to[at++] = *words;
    }
    to[at++] = '\n';
    to[at] = 0;
    return at;
}

// Takes the secret out of what pinentry said, in its place: `D` lines hold it, with some signs as %25.
static int read_pinentry(char *said, size_t *len) {
    size_t to = 0;
    int given = 0;
    for (char *line = said, *next; line && *line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        if (!strncmp(line, "D ", 2)) {
            given = 1;
            for (char *c = line + 2; *c; c++) {
                int one = *c == '%' ? digit(c[1]) : -1, two = one >= 0 ? digit(c[2]) : -1;
                if (two >= 0) c += 2;
                said[to++] = two >= 0 ? (char)(one * 16 + two) : *c;
            }
        } else if (!strncmp(line, "ERR ", 4)) {
            // The lower half is the reason: 62 it took too long, 99 and 198 the user said no. Everything else means that there was no window.
            unsigned long why = strtoul(line + 4, NULL, 10) & 0xFFFF;
            return why == 99 || why == 198 || why == 62 ? CANCELLED : NOT_HERE;
        }
    }
    *len = to;
    return given ? GIVEN : CANCELLED;
}

static int by_pinentry(const char *program, const char *title, const char *words, char *said, size_t *len) {
    char lines[8 * WORDS_ROOM];
    size_t n = add_line(lines, 0, sizeof lines, "SETTITLE ", title);
    n = add_line(lines, n, sizeof lines, "SETDESC ", words);
    n = add_line(lines, n, sizeof lines, "SETPROMPT ", "Password:");
    n = add_line(lines, n, sizeof lines, "SETTIMEOUT 290", "");
    n = add_line(lines, n, sizeof lines, "GETPIN", "");
    Ask a = { .out = said, .room = SAID_ROOM, .input = (const uint8_t *)lines, .sent = n, .limit_ms = PATIENCE_MS, .over = is_over };
    int code = vein_ask((char *[]){ (char *)program, NULL }, &a);
    if (code == -1) return CANCELLED;
    // It first says that it is there. One that says nothing did not start.
    if (a.got == 0) return NOT_HERE;
    return read_pinentry(said, len);
}

static int by_dialog(const char *program, const char *title, const char *words, char *said, size_t *len) {
    char name[WORDS_ROOM + 16], text[2 * WORDS_ROOM + 16];
    int zenity = !strcmp(program, "zenity");
    snprintf(name, sizeof name, "--title=%s", title);
    // What zenity shows can hold signs such as \n. A single backslash is one of the user's.
    size_t at = zenity ? (size_t)snprintf(text, sizeof text, "--text=") : 0;
    // For kdialog the words stand alone, and must not look like one of its options.
    if (!zenity && words[0] == '-') text[at++] = ' ';
    for (const char *c = words; *c; c++) { if (zenity && *c == '\\') text[at++] = '\\'; text[at++] = *c; }
    text[at] = 0;
    char *by_zenity[] = { "zenity", "--entry", "--hide-text", name, text, NULL };
    char *by_kdialog[] = { "kdialog", name, "--password", text, NULL };
    Ask a = { .out = said, .room = SAID_ROOM, .limit_ms = PATIENCE_MS, .over = is_over };
    int code = vein_ask(zenity ? by_zenity : by_kdialog, &a);
    if (code != 0) return code == 126 || code == 127 ? NOT_HERE : CANCELLED;
    *len = a.got > 0 && said[a.got - 1] == '\n' ? a.got - 1 : a.got;
    return GIVEN;
}

uint64_t vein_ask_secret(const uint8_t *title, size_t tn, const uint8_t *words, size_t wn, uint8_t *out, uint64_t room) {
    // Those without a window of their own ask in a terminal, which Vein does not have. The one that is only called `pinentry` can be one of them.
    static const char *const kde[] = { "pinentry-qt", "pinentry-qt6", "pinentry-qt5", "kdialog", "pinentry-gnome3", "pinentry-gtk-2", "zenity", NULL };
    static const char *const others[] = { "pinentry-gnome3", "pinentry-gtk-2", "pinentry-qt", "pinentry-qt6", "pinentry-qt5", "zenity", "kdialog", NULL };
    const char *wayland = getenv("WAYLAND_DISPLAY"), *x = getenv("DISPLAY"), *desk = getenv("XDG_CURRENT_DESKTOP");
    if ((!wayland || !wayland[0]) && (!x || !x[0])) return UINT64_MAX;
    char name[WORDS_ROOM], text[WORDS_ROOM];
    plain(title, tn, 0, name);
    plain(words, wn, 1, text);
    char *said = malloc(SAID_ROOM);
    if (!said) return UINT64_MAX;
    uint64_t answer = UINT64_MAX;
    for (const char *const *program = desk && strstr(desk, "KDE") ? kde : others; *program && answer == UINT64_MAX && !is_over(); program++) {
        if (!vein_has(*program)) continue;
        size_t len = 0;
        int how = !strncmp(*program, "pinentry", 8) ? by_pinentry(*program, name, text, said, &len) : by_dialog(*program, name, text, said, &len);
        if (how == CANCELLED) answer = NO_ANSWER;
        if (how == GIVEN) { answer = len; if (out && len <= room) memcpy(out, said, len); }
        explicit_bzero(said, SAID_ROOM);
    }
    free(said);
    if (answer == UINT64_MAX && is_over()) answer = NO_ANSWER;
    return answer;
}
