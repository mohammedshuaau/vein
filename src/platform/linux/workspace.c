// Opening, revealing and editing items on Linux via `xdg-open` (never via shell).
#include "vein_linux.h"
#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static char *dup_safe(const uint8_t *s, size_t n) {
    if (!s || n == 0 || n > 8192) return NULL;
    for (size_t i = 0; i < n; i++) if (s[i] < 32 || s[i] == 127) return NULL;
    if (n >= 2 && ((s[0] == '\\' && s[1] == '\\') || (s[0] == '/' && s[1] == '/'))) return NULL;
    char *out = (char *)malloc(n + 1);
    if (!out) return NULL;
    memcpy(out, s, n);
    out[n] = '\0';
    return out;
}

#include "../launch.h"

int32_t vein_watch_launch(const uint8_t *target, size_t n, uint32_t id) {
    return bind_launch(target, n, id);
}

// Whether `dir`, `len` letters long, is the folder for apps below `base`, one of a list with colons between them.
static int below_one(const char *dir, size_t len, const char *base) {
    static const char apps[] = "/applications";
    while (base && *base) {
        size_t n = strcspn(base, ":"), end = n;
        while (end > 1 && base[end - 1] == '/') end--;
        if (base[0] == '/' && len == end + sizeof apps - 1 && strncmp(dir, base, end) == 0 && strncmp(dir + end, apps, sizeof apps - 1) == 0) return 1;
        base += n + (base[n] == ':');
    }
    return 0;
}

// Whether it is the file of an app in one of the folders for them, the same ones that the list of apps is made from (src/platform/linux/apps.blood). Such a file
// names a program to run, so one from elsewhere, such as a download, is only opened like any other file.
static int is_installed_app(const char *path) {
    size_t n = strlen(path);
    const char *name = strrchr(path, '/'), *home = getenv("HOME");
    char own[4096];
    if (path[0] != '/' || n < 9 || strcmp(path + n - 8, ".desktop") != 0 || strstr(path, "/../") || access(path, R_OK) != 0) return 0;
    size_t dir = (size_t)(name - path);
    if (home && snprintf(own, sizeof own, "%s/.local/share:%s/.local/share/flatpak/exports/share", home, home) < (int)sizeof own && below_one(path, dir, own)) return 1;
    return below_one(path, dir, getenv("XDG_DATA_HOME")) || below_one(path, dir, getenv("XDG_DATA_DIRS"))
        || below_one(path, dir, "/var/lib/flatpak/exports/share:/usr/local/share:/usr/share:/var/lib/snapd/desktop");
}

int32_t vein_open(const uint8_t *s, size_t n) {
    char *target = dup_safe(s, n);
    if (!target) return 0;
    int32_t ok = 0;
    if (strncmp(target, "gnome-control-center:", 21) == 0) {
        char *argv[] = { "gnome-control-center", target + 21, NULL };
        ok = vein_spawn_argv(argv);
    } else if (is_installed_app(target)) {
        char *argv[] = { "gio", "launch", target, NULL };
        ok = vein_spawn_argv(argv);
    } else {
        char *argv[] = { "xdg-open", target, NULL };
        ok = vein_spawn_argv(argv);
    }
    if (ok) accepted_launch(s, n);
    free(target);
    return ok;
}

int32_t vein_reveal(const uint8_t *s, size_t n) {
    char *path = dup_safe(s, n);
    if (!path) return 0;
    char *dir = dirname(path);
    char *argv[] = { "xdg-open", dir, NULL };
    int32_t ok = vein_spawn_argv(argv);
    free(path);
    return ok;
}

// Editors that draw in a terminal and would be seen by nobody without one.
static int needs_terminal(const char *program) {
    static const char *const known[] = { "vi", "vim", "nvim", "nano", "pico", "micro", "hx", "helix", "kak", "ne", "joe", "mcedit", "ed", "ex", "emacs-nox", NULL };
    const char *name = strrchr(program, '/');
    name = name ? name + 1 : program;
    for (int i = 0; known[i]; i++) if (strcmp(name, known[i]) == 0) return 1;
    return 0;
}

int32_t vein_edit(const uint8_t *s, size_t n) {
    enum { WORDS = 12 };
    char *path = dup_safe(s, n), *argv[WORDS + 5];
    if (!path) return 0;
    const char *editor = getenv("VISUAL");
    if (!editor || !editor[0]) editor = getenv("EDITOR");
    // It can have words of its own, as in `code --wait`.
    char *own = editor && *editor ? strdup(editor) : NULL, *rest = NULL;
    char *first = own ? strtok_r(own, " ", &rest) : NULL;
    int at = 0;
    if (first && needs_terminal(first)) {
        if (vein_has("x-terminal-emulator")) { argv[at++] = "x-terminal-emulator"; argv[at++] = "-e"; } else first = NULL;
    }
    if (!first) argv[at++] = "xdg-open";
    for (char *word = first; word && at < WORDS + 3; word = strtok_r(NULL, " ", &rest)) argv[at++] = word;
    argv[at++] = path;
    argv[at] = NULL;
    int32_t ok = vein_spawn_argv(argv);
    free(own);
    free(path);
    return ok;
}
