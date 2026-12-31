// XDG autostart (`0600`) and single-instance `flock` (`O_NOFOLLOW`) + `SO_PEERCRED` socket on Linux.
#include "autostart.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

static int build_autostart_path(char *buf, size_t cap) {
    const char *cfg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    if (cfg && cfg[0]) return snprintf(buf, cap, "%s/autostart/vein.desktop", cfg);
    if (home && home[0]) return snprintf(buf, cap, "%s/.config/autostart/vein.desktop", home);
    return -1;
}

// Puts `path` into quotes as a desktop file wants it: signs with a meaning get a backslash, which is itself written twice, and `%` is doubled.
static int quoted(const char *path, char *out, size_t room) {
    size_t at = 0;
    out[at++] = '"';
    for (; *path; path++) {
        if (at + 8 >= room || (unsigned char)*path < 32) return 0;
        if (strchr("\"`$\\", *path)) { out[at++] = '\\'; out[at++] = '\\'; if (*path == '\\') out[at++] = '\\'; }
        if (*path == '%') out[at++] = '%';
        out[at++] = *path;
    }
    out[at++] = '"';
    out[at] = 0;
    return 1;
}

static int make_folders(char *path) {
    for (char *c = path + 1; *c; c++) {
        if (*c != '/') continue;
        *c = 0;
        int bad = mkdir(path, 0700) != 0 && errno != EEXIST;
        *c = '/';
        if (bad) return 0;
    }
    return 1;
}

uint32_t vein_login(uint32_t want) {
    char path[1024];
    int wide = build_autostart_path(path, sizeof path);
    if (wide <= 0 || (size_t)wide >= sizeof path) return 3;
    if (want == 0) return unlink(path) == 0 || errno == ENOENT ? 0 : 3;
    if (want == 1) {
        char exe[1024], name[2400], body[2800];
        ssize_t len = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
        if (len <= 0 || (size_t)len >= sizeof(exe) - 1) return 3;
        exe[len] = '\0';
        vein_plain_program(exe);
        if (access(exe, X_OK) != 0 || !quoted(exe, name, sizeof name) || !make_folders(path)) return 3;
        int n = snprintf(body, sizeof body, "[Desktop Entry]\nType=Application\nName=Vein\nExec=%s\nX-GNOME-Autostart-enabled=true\n", name);
        int fd = open(path, O_CREAT | O_WRONLY | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0) return 3;
        int whole = n > 0 && (size_t)n < sizeof body && write(fd, body, (size_t)n) == n;
        if (close(fd) != 0 || !whole) { unlink(path); return 3; }
    }
    Autostart now;
    return !read_autostart(path, &now) ? 0 : now.off ? 2 : 1;
}

static void *sock_listener(void *arg) {
    int srv = *(int *)arg;
    free(arg);
    for (;;) {
        int cli = accept4(srv, NULL, NULL, SOCK_CLOEXEC);
        if (cli < 0) {
            // Without free file handles this would come back at once, for ever.
            if (errno != EINTR && errno != ECONNABORTED) sleep(1);
            continue;
        }
#ifdef SO_PEERCRED
        struct ucred cred;
        socklen_t clen = sizeof(cred);
        if (getsockopt(cli, SOL_SOCKET, SO_PEERCRED, &cred, &clen) == 0 && cred.uid == geteuid()) {
            vein_post(EV_OPEN);
        }
#else
        vein_post(EV_OPEN);
#endif
        close(cli);
    }
    return NULL;
}

int32_t vein_only(const uint8_t *s, size_t n) {
    if (!s || n == 0 || n >= 1000) return 1;
    char path[1024];
    memcpy(path, s, n); path[n] = '\0';
    int fd = open(path, O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return 1;
    const char *rt = getenv("XDG_RUNTIME_DIR");
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    // One for each place of Vein's data, or a copy with another home would take the socket of the first away (FNV-1a).
    uint64_t sum = 14695981039346656037ULL;
    for (size_t i = 0; i < n; i++) sum = (sum ^ s[i]) * 1099511628211ULL;
    // Without a folder of the session it stands beside the lock, where only the user gets in as well.
    int wide = rt && rt[0] ? snprintf(addr.sun_path, sizeof(addr.sun_path), "%s/vein-%016llx.sock", rt, (unsigned long long)sum) : snprintf(addr.sun_path, sizeof(addr.sun_path), "%s.sock", path);
    int has_sock = wide > 0 && wide < (int)sizeof(addr.sun_path);
    // Some disks on the network know no locks. Vein starts there, and cannot tell whether it is the only one.
    if (flock(fd, LOCK_EX | LOCK_NB) != 0 && errno == EWOULDBLOCK) {
        close(fd);
        if (has_sock) {
            int cli = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
            if (cli >= 0) {
                if (connect(cli, (struct sockaddr *)&addr, sizeof(addr)) == 0) { ssize_t w = write(cli, "1", 1); (void)w; }
                close(cli);
            }
        }
        return 0;
    }
    if (has_sock) {
        unlink(addr.sun_path);
        int srv = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (srv >= 0) {
            if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) == 0 && listen(srv, 4) == 0) {
                chmod(addr.sun_path, 0600);
                int *arg = (int *)malloc(sizeof(int));
                if (arg) { *arg = srv; pthread_t tid; if (pthread_create(&tid, NULL, sock_listener, arg) == 0) pthread_detach(tid); else { free(arg); close(srv); } }
            } else { close(srv); }
        }
    }
    return 1;
}
