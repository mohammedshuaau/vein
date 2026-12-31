// A file descriptor tracks the selected vnode, including unlink during an atomic save.
#import "vein_mac.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static dispatch_source_t watch;

void vein_watch_file_end(void) {
    if (watch) dispatch_source_cancel(watch);
    watch = nil;
}

int32_t vein_watch_file(const uint8_t *path, size_t n, uint32_t id) {
    vein_watch_file_end();
    if (!n) return 1;
    if (!path || path[0] != '/' || n >= PATH_MAX || memchr(path, 0, n)) return 0;
    char name[PATH_MAX];
    memcpy(name, path, n);
    name[n] = 0;
    int fd = open(name, O_EVTONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return 0;
    struct stat info;
    if (fstat(fd, &info) || !S_ISREG(info.st_mode)) { close(fd); return 0; }
    unsigned long flags = DISPATCH_VNODE_WRITE | DISPATCH_VNODE_DELETE | DISPATCH_VNODE_RENAME |
                          DISPATCH_VNODE_EXTEND | DISPATCH_VNODE_REVOKE | DISPATCH_VNODE_LINK;
    watch = dispatch_source_create(DISPATCH_SOURCE_TYPE_VNODE, fd, flags, dispatch_get_global_queue(QOS_CLASS_UTILITY, 0));
    if (!watch) { close(fd); return 0; }
    dispatch_source_set_cancel_handler(watch, ^{ close(fd); });
    dispatch_source_set_event_handler(watch, ^{ vein_post(0x80000000u | id); });
    dispatch_resume(watch);
    return 1;
}
