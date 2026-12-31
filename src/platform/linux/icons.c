// Finds the picture file that an app names in its `.desktop` file, by the icon theme specification of freedesktop.org: the user's theme, those that it
// builds on, then hicolor, then the old folder without themes.
#include "icons.h"
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

enum { PATH_ROOM = 1024, NAME_ROOM = 256, PLACES_MAX = 24, THEMES_MAX = 12, INDEX_MAX = 1 << 20, WORSE = 100000 };

typedef struct { char at[PLACES_MAX][PATH_ROOM]; int count; } Places;
typedef struct { char name[THEMES_MAX][NAME_ROOM]; int count; } Themes;
typedef struct { char path[PATH_ROOM]; int score; } Found;

char *vein_read_file(const char *path, size_t most, size_t *len) {
    // Opening a pipe would wait for somebody who writes into it.
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    struct stat st;
    char *text = NULL;
    if (fd >= 0 && fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0 && (size_t)st.st_size <= most && (text = malloc((size_t)st.st_size + 1))) {
        size_t got = 0, all = (size_t)st.st_size;
        ssize_t r;
        while (got < all && (r = read(fd, text + got, all - got)) > 0) got += (size_t)r;
        text[got] = 0;
        *len = got;
    }
    if (fd >= 0) close(fd);
    return text;
}

// The value of `key` in the group `[group]`. 0 when it has none.
static int value_of(const char *text, const char *group, const char *key, char *out, size_t room) {
    size_t gn = strlen(group), kn = strlen(key);
    int inside = 0;
    for (const char *line = text; *line;) {
        size_t n = strcspn(line, "\r\n");
        // A group stands in one piece.
        if (line[0] == '[' && inside) return 0;
        if (line[0] == '[') inside = n == gn + 2 && !strncmp(line + 1, group, gn) && line[gn + 1] == ']';
        else if (inside && n > kn && !strncmp(line, key, kn)) {
            const char *v = line + kn;
            v += strspn(v, " \t");
            if (*v == '=') {
                v++;
                v += strspn(v, " \t");
                size_t len = (size_t)(line + n - v);
                while (len > 0 && (v[len - 1] == ' ' || v[len - 1] == '\t')) len--;
                if (len >= room) return 0;
                memcpy(out, v, len);
                out[len] = 0;
                return len > 0;
            }
        }
        line += n;
        line += strspn(line, "\r\n");
    }
    return 0;
}

static void add_place(Places *p, const char *base, size_t len, const char *rest) {
    if (p->count == PLACES_MAX || !base || !len || base[0] != '/' || len > 800) return;
    char *to = p->at[p->count];
    snprintf(to, PATH_ROOM, "%.*s%s", (int)len, base, rest);
    // Folders that are not there are not looked at again for each size.
    for (int i = 0; i < p->count; i++) if (!strcmp(p->at[i], to)) return;
    if (access(to, X_OK) == 0) p->count++;
}

static void find_places(Places *p) {
    const char *home = getenv("HOME"), *own = getenv("XDG_DATA_HOME"), *all = getenv("XDG_DATA_DIRS");
    p->count = 0;
    if (home) add_place(p, home, strlen(home), "/.icons");
    if (own && own[0]) add_place(p, own, strlen(own), "/icons"); else if (home) add_place(p, home, strlen(home), "/.local/share/icons");
    if (home) add_place(p, home, strlen(home), "/.local/share/flatpak/exports/share/icons");
    for (const char *d = all && all[0] ? all : "/usr/local/share:/usr/share"; *d;) {
        size_t n = strcspn(d, ":");
        add_place(p, d, n, "/icons");
        d += n + (d[n] == ':');
    }
    static const char *const more[] = { "/var/lib/flatpak/exports/share/icons", "/usr/local/share/icons", "/usr/share/icons", "/var/lib/snapd/desktop/icons" };
    for (size_t i = 0; i < sizeof more / sizeof *more; i++) add_place(p, more[i], strlen(more[i]), "");
}

// A name that is only a name, and cannot lead somewhere else.
static int is_plain(const char *name) {
    if (!name[0] || name[0] == '.' || strlen(name) >= NAME_ROOM) return 0;
    for (const char *c = name; *c; c++) if (*c == '/' || (unsigned char)*c < 32) return 0;
    return 1;
}

static void add_theme(Themes *t, const char *name) {
    if (!is_plain(name) || t->count == THEMES_MAX) return;
    for (int i = 0; i < t->count; i++) if (!strcmp(t->name[i], name)) return;
    snprintf(t->name[t->count++], NAME_ROOM, "%s", name);
}

static int ask_setting(const char *schema, char *out, size_t room) {
    Ask a = { .out = out, .room = room, .limit_ms = 1500 };
    if (vein_ask((char *[]){ "gsettings", "get", (char *)schema, "icon-theme", NULL }, &a) != 0 || a.got < 3 || out[0] != '\'') return 0;
    memmove(out, out + 1, a.got);
    out[strcspn(out, "'")] = 0;
    return out[0] != 0;
}

static void read_theme_name(char *out, size_t room) {
    const char *desk = getenv("XDG_CURRENT_DESKTOP"), *home = getenv("HOME"), *config = getenv("XDG_CONFIG_HOME");
    char path[PATH_ROOM];
    int kde = desk && strstr(desk, "KDE") != NULL;
    if (kde && (config || home)) {
        snprintf(path, sizeof path, "%s%s/kdeglobals", config && config[0] ? config : home, config && config[0] ? "" : "/.config");
        size_t n;
        char *text = vein_read_file(path, INDEX_MAX, &n);
        int told = text && value_of(text, "Icons", "Theme", out, room);
        free(text);
        if (told) return;
    }
    if (kde) { snprintf(out, room, "breeze"); return; }
    if (desk && strstr(desk, "Cinnamon") && ask_setting("org.cinnamon.desktop.interface", out, room)) return;
    if (!ask_setting("org.gnome.desktop.interface", out, room)) out[0] = 0;
}

// Asking the desktop starts a program, so the answer holds for a minute: pictures are asked for by the hundred.
static void theme_name(char *out, size_t room) {
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    static char known[NAME_ROOM];
    static time_t since;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    pthread_mutex_lock(&lock);
    if (!since || now.tv_sec - since > 60) { read_theme_name(known, sizeof known); since = now.tv_sec ? now.tv_sec : 1; }
    snprintf(out, room, "%s", known);
    pthread_mutex_unlock(&lock);
}

static int is_file(const char *path) { return access(path, R_OK) == 0; }

// Looks for the name in one folder. The lower the score, the better it fits: not below `side`, and as near to it as possible.
static void look_in(const char *folder, const char *name, int size, int side, Found *best) {
    static const char *const kinds[] = { "png", "svg" };
    for (int i = 0; i < 2; i++) {
        // One that is drawn from lines fits everywhere. Yet one that was made for just this size is the finer picture.
        int score = size == 0 ? 1 + i : i == 1 ? 2 + abs(size - side) / 8 : size >= side ? size - side : WORSE + side - size;
        char path[PATH_ROOM];
        if (score >= best->score) continue;
        int n = snprintf(path, sizeof path, "%s/%s.%s", folder, name, kinds[i]);
        if (n > 0 && n < (int)sizeof path && is_file(path)) { memcpy(best->path, path, (size_t)n + 1); best->score = score; }
    }
}

static int number_in(const char *index, const char *group, const char *key, int otherwise) {
    char text[16];
    int n = value_of(index, group, key, text, sizeof text) ? atoi(text) : otherwise;
    return n >= 0 && n < 4096 ? n : otherwise;
}

static void look_in_theme(const Places *places, const char *theme, const char *folder, const char *name, int size, int side, Found *best) {
    char path[PATH_ROOM];
    for (int i = 0; i < places->count; i++) {
        int n = snprintf(path, sizeof path, "%s/%s/%s", places->at[i], theme, folder);
        if (n > 0 && n < (int)sizeof path) look_in(path, name, size, side, best);
    }
}

// What a theme says about its folders is a group for each of them, in any order. They are taken as they come, in one walk.
static void search_theme(const Places *places, const char *theme, const char *name, int side, Themes *more, Found *best) {
    char path[PATH_ROOM], list[1024], group[NAME_ROOM];
    char *index = NULL;
    size_t len = 0;
    for (int i = 0; i < places->count && !index; i++) {
        snprintf(path, sizeof path, "%.700s/%.255s/index.theme", places->at[i], theme);
        index = vein_read_file(path, INDEX_MAX, &len);
    }
    if (!index) {
        // Apps put theirs into hicolor also where nobody describes it.
        static const int sizes[] = { 16, 22, 24, 32, 48, 64, 96, 128, 192, 256, 512 };
        if (strcmp(theme, "hicolor") != 0) return;
        look_in_theme(places, theme, "scalable/apps", name, 0, side, best);
        for (size_t i = 0; i < sizeof sizes / sizeof *sizes; i++) {
            snprintf(group, sizeof group, "%dx%d/apps", sizes[i], sizes[i]);
            look_in_theme(places, theme, group, name, sizes[i], side, best);
        }
        return;
    }
    if (value_of(index, "Icon Theme", "Inherits", list, sizeof list)) {
        for (char *rest = NULL, *one = strtok_r(list, ", ", &rest); one; one = strtok_r(NULL, ", ", &rest)) add_theme(more, one);
    }
    int folders = 0;
    for (const char *at = index; (at = strchr(at, '[')) && folders < 1000; at++) {
        size_t n = strcspn(at, "]\r\n");
        if ((at != index && at[-1] != '\n') || at[n] != ']' || n < 2 || n > sizeof group) continue;
        snprintf(group, sizeof group, "%.*s", (int)(n - 1), at + 1);
        // Only folders with a size, and none that lead out of the theme.
        if (group[0] == '/' || strstr(group, "..") || !strcmp(group, "Icon Theme")) continue;
        folders++;
        // Read from here on, or a large theme would be walked through again for each of its folders.
        int size = number_in(at, group, "Size", -1), scale = number_in(at, group, "Scale", 1);
        char kind[16];
        if (size <= 0) continue;
        if (value_of(at, group, "Type", kind, sizeof kind) && !strcmp(kind, "Scalable") && number_in(at, group, "MaxSize", size) >= side && number_in(at, group, "MinSize", size) <= side) size = 0;
        look_in_theme(places, theme, group, name, size * (scale > 0 ? scale : 1), side, best);
    }
    free(index);
}

int vein_icon_file(const char *desktop, int side, char *out, size_t room) {
    size_t len;
    char name[PATH_ROOM], theme[NAME_ROOM];
    char *text = vein_read_file(desktop, INDEX_MAX, &len);
    int named = text && value_of(text, "Desktop Entry", "Icon", name, sizeof name);
    free(text);
    if (!named) return 0;
    if (name[0] == '/') { snprintf(out, room, "%s", name); return strlen(name) < room; }
    char *dot = strrchr(name, '.');
    if (dot && (!strcmp(dot, ".png") || !strcmp(dot, ".svg") || !strcmp(dot, ".xpm"))) *dot = 0;
    if (!is_plain(name)) return 0;
    Places *places = malloc(sizeof *places);
    Themes *themes = calloc(1, sizeof *themes);
    Found best = { .score = 2 * WORSE };
    if (places && themes) {
        find_places(places);
        theme_name(theme, sizeof theme);
        add_theme(themes, theme);
        // A theme that has it at all comes before the ones that it builds on. Of these hicolor is always the last.
        for (int i = 0; i < themes->count && !best.path[0]; i++) if (strcmp(themes->name[i], "hicolor")) search_theme(places, themes->name[i], name, side, themes, &best);
        if (!best.path[0]) search_theme(places, "hicolor", name, side, themes, &best);
        // Desktops without a theme of their own still have one of these for the names that everybody uses.
        static const char *const usual[] = { "Adwaita", "breeze" };
        for (int i = 0; i < 2 && !best.path[0]; i++) search_theme(places, usual[i], name, side, themes, &best);
        for (int i = 0; i < places->count && !best.path[0]; i++) look_in(places->at[i], name, side, side, &best);
        if (!best.path[0]) look_in("/usr/share/pixmaps", name, side, side, &best);
    }
    free(places);
    free(themes);
    if (!best.path[0] || strlen(best.path) >= room) return 0;
    strcpy(out, best.path);
    return 1;
}
