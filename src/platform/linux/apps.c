// What starts at login, and ending a program.
// Which processes are apps, and what an app uses on disk, is not told here: packages belong to the distribution.
#include "autostart.h"
#include <dirent.h>
#include <errno.h>
#include <signal.h>
#include <stdlib.h>

#ifndef VEIN_ROOT
#define VEIN_ROOT ""
#endif

enum { PATH_BYTES = 4096, TEXT_MAX_BYTES = 512 * 1024, FILES_MAX = 1000 };

typedef struct { char *text; size_t len; } Text;

uint64_t vein_app_facts(const uint8_t *path, uint64_t path_len, uint32_t deep, uint8_t *out, uint64_t cap) {
    (void)path; (void)path_len; (void)deep; (void)out; (void)cap;
    return 0;
}

// Nobody can tell here, so nothing is taken for left over.
int32_t vein_app_known(const uint8_t *id, uint64_t id_len, const uint8_t *except, uint64_t except_len) { (void)id; (void)id_len; (void)except; (void)except_len; return 1; }

uint64_t vein_running_apps(uint8_t *out, uint64_t cap) { (void)out; (void)cap; return 0; }

static void plain(char *text) { for (; *text; text++) if ((unsigned char)*text < 32 || *text == 127) *text = ' '; }

static void add_entry(Text *all, const char *file, int who) {
    Autostart a;
    if (!read_autostart(file, &a)) return;
    plain(a.name);
    plain(a.program);
    int n = snprintf(all->text + all->len, TEXT_MAX_BYTES - all->len, "%d\t%d\t%s\t%s\t%s\n", who, a.off ? 2 : 1, a.name, a.program, file);
    if (n > 0 && (size_t)n < TEXT_MAX_BYTES - all->len) all->len += (size_t)n;
}

enum { FOLDERS_MAX = 12 };
typedef struct { char at[FOLDERS_MAX][PATH_BYTES]; int count; } Folders;

// A file in an earlier folder takes the place of one with the same name in a later one.
static int is_replaced(const Folders *all, int before, const char *name) {
    char path[PATH_BYTES];
    for (int i = 0; i < before; i++) {
        int n = snprintf(path, sizeof path, "%s/%s", all->at[i], name);
        if (n > 0 && n < (int)sizeof path && access(path, F_OK) == 0) return 1;
    }
    return 0;
}

static void add_folder(Text *all, const Folders *folders, int which, int who) {
    DIR *dir = opendir(folders->at[which]);
    if (!dir) return;
    struct dirent *entry;
    for (int count = 0; count < FILES_MAX && (entry = readdir(dir));) {
        size_t len = strlen(entry->d_name);
        char path[PATH_BYTES];
        if (len < 9 || strcmp(entry->d_name + len - 8, ".desktop") != 0 || is_replaced(folders, which, entry->d_name)) continue;
        count++;
        int n = snprintf(path, sizeof path, "%s/%s", folders->at[which], entry->d_name);
        int odd = 0;
        for (const char *c = entry->d_name; *c; c++) odd |= (unsigned char)*c < 32;
        if (n > 0 && n < (int)sizeof path && !odd) add_entry(all, path, who);
    }
    closedir(dir);
}

static void name_folder(Folders *all, const char *base, int len, const char *rest) {
    if (all->count == FOLDERS_MAX || len <= 0 || base[0] != '/') return;
    int n = snprintf(all->at[all->count], PATH_BYTES, "%.*s%s/autostart", len, base, rest);
    if (n > 0 && n < PATH_BYTES) all->count++;
}

uint64_t vein_login_programs(const uint8_t *home, uint64_t home_len, uint8_t *out, uint64_t cap) {
    const char *config = getenv("XDG_CONFIG_HOME"), *shared = getenv("XDG_CONFIG_DIRS");
    Text all = { .text = malloc(TEXT_MAX_BYTES) };
    Folders *folders = calloc(1, sizeof *folders);
    if (!all.text || !folders) { free(all.text); free(folders); return 0; }
    if (config && config[0] == '/') name_folder(folders, config, (int)strnlen(config, PATH_BYTES), "");
    else if (home && home_len < 2048) name_folder(folders, (const char *)home, (int)home_len, "/.config");
    int own = folders->count;
    if (!shared || !shared[0]) shared = VEIN_ROOT "/etc/xdg";
    for (const char *p = shared; *p;) {
        size_t n = strcspn(p, ":");
        if (n < PATH_BYTES) name_folder(folders, p, (int)n, "");
        p += n + (p[n] == ':');
    }
    for (int i = 0; i < folders->count; i++) add_folder(&all, folders, i, i < own ? 0 : 1);
    free(folders);
    uint64_t len = all.len;
    if (out && len <= cap) memcpy(out, all.text, len);
    free(all.text);
    return len;
}

int32_t vein_end_process(uint32_t number, const uint8_t *path, uint64_t path_len, uint32_t force) {
    char link[128], now[PATH_BYTES];
    pid_t pid = (pid_t)number;
    if (!path || path_len == 0 || path_len >= PATH_BYTES || pid <= 1 || pid == getpid()) return -1;
    snprintf(link, sizeof link, VEIN_ROOT "/proc/%d/exe", (int)pid);
    ssize_t len = readlink(link, now, sizeof now - 1);
    if (len <= 0) return errno == ENOENT ? 0 : -1;
    now[len] = 0;
    vein_plain_program(now);
    if (strlen(now) != path_len || memcmp(now, path, path_len) != 0) return 0;
    if (kill(pid, force ? SIGKILL : SIGTERM) == 0) return 1;
    return errno == ESRCH ? 0 : -1;
}

// Packages belong to the distribution, so the app manager removes nothing here.
uint64_t vein_trash(const uint8_t *path, uint64_t path_len, uint8_t *out, uint64_t cap) {
    (void)path; (void)path_len;
    if (out && cap >= 3) memcpy(out, "-2\t", 3);
    return 3;
}

// Every app has a file in a folder here.
uint64_t vein_store_apps(uint8_t *out, uint64_t cap) { (void)out; (void)cap; return 0; }
