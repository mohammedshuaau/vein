// Block until the watched inode changes or the listener is cancelled.
#include "listener.h"
#include <limits.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/stat.h>

static VeinListener file;

void vein_watch_file_end(void) { end_listener(&file); }

int32_t vein_watch_file(const uint8_t *path, size_t n, uint32_t id) {
    vein_watch_file_end();
    if (!n) return 1;
    if (!path || path[0] != '/' || n >= PATH_MAX || memchr(path, 0, n)) return 0;
    char name[PATH_MAX];
    memcpy(name, path, n);
    name[n] = 0;
    struct stat info;
    if (lstat(name, &info) || !S_ISREG(info.st_mode)) return 0;
    int changes = inotify_init1(IN_CLOEXEC);
    if (changes < 0) return 0;
    uint32_t mask = IN_MODIFY | IN_DELETE_SELF | IN_MOVE_SELF | IN_ATTRIB | IN_DONT_FOLLOW | IN_ONESHOT;
    if (inotify_add_watch(changes, name, mask) < 0) { close(changes); return 0; }
    return start_listener(&file, changes, 0x80000000u | id, NULL);
}
