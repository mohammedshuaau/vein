// What Vein puts on the clipboard: text, files and pictures, each under the names that other programs look for.
#include "board.h"
#include "../test_store.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static void offer(Own *own, const char *name, uint8_t blob) { own->names[own->count].name = name; own->names[own->count++].blob = blob; }

static int put(Own *own) {
    offer(own, board_own_mark(), 0);
    return board_ask(ASK_PUT, own, 0, NULL) == 1;
}

// For a Wayland desktop without either way in: this program borrows the keyboard for a moment to copy.
static int copy_with_program(const uint8_t *s, size_t n, int secret) {
    int ends[2];
    if (!board_is_set("WAYLAND_DISPLAY") || pipe2(ends, O_CLOEXEC) != 0) return 0;
    sigset_t broken, before;
    sigemptyset(&broken);
    sigaddset(&broken, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &broken, &before);
    pid_t pid = fork();
    if (pid == 0) {
        dup2(ends[0], 0);
        pthread_sigmask(SIG_SETMASK, &before, NULL);
        execlp("wl-copy", "wl-copy", secret ? "--sensitive" : (char *)NULL, (char *)NULL);
        _exit(127);
    }
    close(ends[0]);
    // It may hang like any other program, and Vein's window waits for this.
    int64_t end = board_now() + BOARD_WAIT / 2;
    fcntl(ends[1], F_SETFL, O_NONBLOCK);
    for (size_t at = 0; pid > 0 && at < n;) {
        ssize_t w = write(ends[1], s + at, n - at);
        if (w > 0) at += (size_t)w;
        else if (errno != EINTR && !(errno == EAGAIN && board_wait(ends[1], POLLOUT, end))) break;
    }
    close(ends[1]);
    int status = -1;
    if (pid > 0) {
        pid_t over = 0;
        while ((over = waitpid(pid, &status, WNOHANG)) == 0 && board_now() < end) usleep(5000);
        if (over == 0) { kill(pid, SIGKILL); waitpid(pid, &status, 0); }
    }
    // Written to a program that had ended already: the signal waits and is taken away here.
    struct timespec now = { 0 };
    while (sigtimedwait(&broken, NULL, &now) > 0) {}
    pthread_sigmask(SIG_SETMASK, &before, NULL);
    return status != -1 && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static int32_t copy_words(const uint8_t *s, size_t n, int secret) {
    if (vein_test_mode()) return vein_test_copy(s, n);
    if (!s) return 0;
    Own *own = calloc(1, sizeof *own);
    if (!own || !board_add(&own->blobs[0], s, n, BOARD_IMAGE_MAX)) { board_own_free(own); return 0; }
    for (const char *const *name = (const char *const[]){ "text/plain;charset=utf-8", "UTF8_STRING", "text/plain", "STRING", NULL }; *name; name++) offer(own, *name, 0);
    // KDE's clipboard and others leave out what carries this.
    if (secret && board_add(&own->blobs[1], "secret", 6, BOARD_IMAGE_MAX)) offer(own, "x-kde-passwordManagerHint", 1);
    // A secret without its mark would be kept by others, so then it is not copied at all.
    return put(own) || copy_with_program(s, n, secret);
}

int32_t vein_copy(const uint8_t *s, size_t n) { return copy_words(s, n, 0); }
int32_t vein_copy_secret(const uint8_t *s, size_t n) { return copy_words(s, n, 1); }

static int add_text(Bytes *b, const char *text) { return board_add(b, text, strlen(text), BOARD_IMAGE_MAX); }

int32_t vein_clip_put_files(const uint8_t *s, size_t n) {
    if (vein_test_mode() || !s) return 0;
    Own *own = calloc(1, sizeof *own);
    if (!own) return 0;
    Bytes *list = &own->blobs[0], *files = &own->blobs[1], *plain = &own->blobs[2];
    int count = 0, ok = add_text(files, "copy");
    for (size_t at = 0; at < n && ok;) {
        const uint8_t *stop = memchr(s + at, '\n', n - at);
        size_t len = stop ? (size_t)(stop - (s + at)) : n - at;
        char *path = board_text(s + at, len);
        at += len + 1;
        if (path && path[0] == '/' && access(path, F_OK) == 0) {
            ok = add_text(list, "file://") && add_text(files, "\nfile://") && (!count || add_text(plain, "\n")) && add_text(plain, path);
            for (const char *c = path; *c && ok; c++) {
                char sign[4] = { *c, 0 };
                if (!strchr("/-_.~", *c) && !((*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z'))) snprintf(sign, sizeof sign, "%%%02X", (unsigned char)*c);
                ok = add_text(list, sign) && add_text(files, sign);
            }
            ok = ok && add_text(list, "\r\n");
            count++;
        }
        free(path);
    }
    if (!ok || !count) { board_own_free(own); return 0; }
    offer(own, "text/uri-list", 0);
    // What the file managers of GNOME and its relatives want to see.
    offer(own, "x-special/gnome-copied-files", 1);
    offer(own, "text/plain;charset=utf-8", 2);
    offer(own, "UTF8_STRING", 2);
    return put(own);
}

int32_t vein_clip_put_image(const uint8_t *s, size_t n) {
    char *path = vein_test_mode() || !s ? NULL : board_text(s, n);
    int fd = path ? open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK) : -1;
    free(path);
    struct stat st;
    Own *own = fd >= 0 && fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 12 && st.st_size <= BOARD_IMAGE_MAX ? calloc(1, sizeof *own) : NULL;
    static const size_t piece = 65536;
    uint8_t *room = own ? malloc(piece) : NULL;
    int ok = room != NULL;
    for (ssize_t got; ok && (got = read(fd, room, piece)) != 0;) ok = got > 0 && board_add(&own->blobs[0], room, (size_t)got, BOARD_IMAGE_MAX);
    free(room);
    if (fd >= 0) close(fd);
    const uint8_t *b = ok ? own->blobs[0].data : NULL;
    const char *name = !b || own->blobs[0].len < 12 ? NULL : !memcmp(b, "\x89PNG", 4) ? "image/png" : !memcmp(b, "\xff\xd8\xff", 3) ? "image/jpeg" : !memcmp(b, "GIF8", 4) ? "image/gif"
        : !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WEBP", 4) ? "image/webp" : NULL;
    if (!name) { board_own_free(own); return 0; }
    offer(own, name, 0);
    return put(own);
}
