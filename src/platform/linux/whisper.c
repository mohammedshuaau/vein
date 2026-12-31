// What turns a recording into words: whisper.cpp with a model that the user has. Everything stays on this computer, and Vein never fetches a model.
#include "whisper.h"
#include <ctype.h>
#include <glob.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

enum { LIMIT_MS = 600000 };

// Newest first, because the user put it there last. The small models that only find out whether somebody speaks are named alike.
static int find_model(char *out) {
    const char *own = getenv("VEIN_WHISPER_MODEL"), *data = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    if (own && own[0]) return strlen(own) < MODEL_ROOM && access(own, R_OK) == 0 ? (strcpy(out, own), 1) : 0;
    char mine[MODEL_ROOM] = "";
    if (data && data[0] == '/') snprintf(mine, sizeof mine, "%s/vein/speech/ggml-*.bin", data);
    else if (home) snprintf(mine, sizeof mine, "%s/.local/share/vein/speech/ggml-*.bin", home);
    // Where Arch, Homebrew and the project itself put them. Debian and Fedora bring none.
    static const char *const shared[] = { "/usr/share/whisper.cpp-model*/ggml-*.bin", "/usr/share/whisper.cpp/models/ggml-*.bin", "/usr/share/whisper-cpp/models/ggml-*.bin",
        "/usr/share/whisper-cpp/ggml-*.bin", "/usr/local/share/whisper.cpp/models/ggml-*.bin", "/usr/local/share/whisper-cpp/ggml-*.bin", "/home/linuxbrew/.linuxbrew/share/whisper-cpp/ggml-*.bin" };
    out[0] = 0;
    for (size_t i = 0; i <= sizeof shared / sizeof *shared && !out[0]; i++) {
        const char *where = i == 0 ? mine : shared[i - 1];
        glob_t all;
        if (!where[0] || glob(where, GLOB_NOSORT, NULL, &all) != 0) continue;
        time_t newest = 0;
        for (size_t k = 0; k < all.gl_pathc; k++) {
            const char *path = all.gl_pathv[k];
            struct stat st;
            if (strstr(path, "/ggml-silero") || strlen(path) >= MODEL_ROOM || access(path, R_OK) != 0 || stat(path, &st) != 0 || !S_ISREG(st.st_mode)) continue;
            if (!out[0] || st.st_mtime > newest) { strcpy(out, path); newest = st.st_mtime; }
        }
        globfree(&all);
    }
    return out[0] != 0;
}

// Whether a model knows only English, as in ggml-base.en.bin and ggml-small.en-q5_1.bin.
static int only_english(const char *model) {
    const char *name = strrchr(model, '/'), *at = strstr(name ? name : model, ".en");
    return at && (at[3] == '.' || at[3] == '-');
}

// The two or three letters at the beginning of a name such as en-US or nl_NL.UTF-8.
static int read_language(const char *from, size_t n, char *out) {
    size_t len = 0;
    while (len < n && len < 4 && isalpha((unsigned char)from[len])) { out[len] = (char)tolower((unsigned char)from[len]); len++; }
    out[len < 4 ? len : 0] = 0;
    return (len == 2 || len == 3) && (len == n || strchr("-_.@", from[len]));
}

int32_t whisper_find(const uint8_t *language, size_t n, Whisper *w, const char **why) {
    static const char *const programs[] = { "whisper-cli", "whisper-cpp", "whisper.cpp" };
    w->program = NULL;
    for (int i = 0; i < 3 && !w->program; i++) if (vein_has(programs[i])) w->program = programs[i];
    if (!w->program) { *why = "Dictation needs whisper.cpp. Install the package with that name, so that there is a program whisper-cli."; return -2; }
    if (!find_model(w->model)) {
        *why = "Dictation needs a speech model for whisper.cpp. Put a file such as ggml-base.bin into ~/.local/share/vein/speech. Its makers offer them to download.";
        return -2;
    }
    if (language && n) {
        if (!read_language((const char *)language, n, w->language)) { *why = "This language is not known."; return -3; }
    } else {
        const char *own = getenv("LC_ALL");
        if (!own || !own[0]) own = getenv("LC_CTYPE");
        if (!own || !own[0]) own = getenv("LANG");
        // Without one it finds out by listening.
        if (!own || !read_language(own, strlen(own), w->language)) strcpy(w->language, only_english(w->model) ? "en" : "auto");
    }
    if (only_english(w->model) && strcmp(w->language, "en") != 0) {
        *why = "The speech model that is there knows only English. Put one without .en in its name into ~/.local/share/vein/speech.";
        return -3;
    }
    return 1;
}

// Makes one line of what it wrote. Remarks such as [BLANK_AUDIO] are no words.
static void tidy(char *text) {
    char *to = text;
    for (const char *c = text; *c; c++) {
        if (*c == '[') {
            size_t n = strspn(c + 1, "ABCDEFGHIJKLMNOPQRSTUVWXYZ_ ");
            if (n > 0 && c[n + 1] == ']') { c += n + 1; continue; }
        }
        if (isspace((unsigned char)*c)) { if (to > text && to[-1] != ' ') *to++ = ' '; } else *to++ = *c;
    }
    while (to > text && to[-1] == ' ') to--;
    *to = 0;
}

int whisper_read(const Whisper *w, const char *recording, char *out, size_t room, int (*over)(void)) {
    Ask a = { .out = out, .room = room, .limit_ms = LIMIT_MS, .over = over };
    char *argv[] = { (char *)w->program, "-m", (char *)w->model, "-f", (char *)recording, "-l", (char *)w->language, "-nt", "-np", NULL };
    if (vein_ask(argv, &a) != 0) return 0;
    tidy(out);
    return 1;
}
