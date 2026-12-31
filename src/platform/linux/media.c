// The file tools on Linux. The system has no code of its own for pictures and documents that is always there, so the user's own
// programs do that work (src/platform/media.blood says which), and this file only keeps the answer to "stop".
#include "vein_linux.h"
#include <errno.h>
#include <ftw.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/vfs.h>
#include <unistd.h>

static _Atomic uint32_t g_stop;

uint32_t vein_media_can(void) { return 0; }

static _Thread_local uint32_t t_listens;
static _Atomic uint32_t g_quit;

uint32_t vein_media_stop(uint32_t how) {
    // Many threads use the same code. "Stop" is meant only for the one of the file tools, and quitting for all.
    if (how == 3) t_listens = 1;
    if (how == 4) atomic_store(&g_quit, 1);
    if (how < 2) atomic_store(&g_stop, how);
    return atomic_load(&g_quit) || (t_listens && atomic_load(&g_stop));
}

uint64_t vein_picture_facts(const uint8_t *s, size_t n, uint8_t *out, size_t room) { (void)s; (void)n; (void)out; (void)room; return 0; }
int32_t vein_picture_make(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn, const uint8_t *p, size_t pn) { (void)f; (void)fn; (void)t; (void)tn; (void)p; (void)pn; return -2; }
int32_t vein_pdf_make(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn, const uint8_t *p, size_t pn) { (void)f; (void)fn; (void)t; (void)tn; (void)p; (void)pn; return -2; }
int32_t vein_words_make(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn) { (void)f; (void)fn; (void)t; (void)tn; return -2; }
int32_t vein_document_make(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn) { (void)f; (void)fn; (void)t; (void)tn; return -2; }
int32_t vein_pdf_pages(const uint8_t *s, size_t n) { (void)s; (void)n; return -2; }
// Linux does not mark files that come from the internet.
int32_t vein_carry_origin(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn) { (void)f; (void)fn; (void)t; (void)tn; return 1; }

static char *path_of(const uint8_t *s, size_t n) {
    char *out = n > 0 && !memchr(s, 0, n) ? malloc(n + 1) : NULL;
    if (out) { memcpy(out, s, n); out[n] = 0; }
    return out;
}

// On Linux this is for one thread, and the programs that it starts take it over.
void vein_step_back(void) { (void)setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10); }

// Programs that keep files in a cloud show them here through FUSE, as ordinary files without a mark. So whatever comes through FUSE counts
// as not here, also a disk that is read that way.
uint32_t vein_file_here(const uint8_t *s, size_t n) {
    char *path = path_of(s, n);
    struct stat st;
    struct statfs disk;
    uint32_t here = path && lstat(path, &st) == 0 && S_ISREG(st.st_mode) && statfs(path, &disk) == 0 && (uint32_t)disk.f_type != 0x65735546;
    free(path);
    return here;
}

// For a file a second name is made first, which fails when it is taken. A folder cannot have two, and one that is taken by a full folder is refused.
static int32_t move_without(const char *from, const char *to) {
    struct stat st;
    if (lstat(from, &st) != 0) return -1;
    if (S_ISREG(st.st_mode)) {
        if (link(from, to) == 0) {
            if (unlink(from) == 0) return 1;
            // It stays where it was, and only there.
            (void)!unlink(to);
            return -1;
        }
        if (errno == EEXIST) return 0;
        // Disks without second names have only the plain way, right after a look.
        if (errno != EPERM && errno != EOPNOTSUPP && errno != ENOSYS) return errno == EXDEV ? -2 : -1;
        if (lstat(to, &st) == 0) return 0;
    }
    return rename(from, to) == 0 ? 1 : errno == EXDEV ? -2 : -1;
}

int32_t vein_move_new(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn) {
    char *from = path_of(f, fn), *to = path_of(t, tn);
    int32_t answer = -1;
    if (from && to) {
        // renameat2 with RENAME_NOREPLACE. -100 is the current folder, which full paths do not use.
#ifdef SYS_renameat2
        int done = (int)syscall(SYS_renameat2, -100, from, -100, to, 1u);
#else
        int done = -1;
        errno = ENOSYS;
#endif
        int why = errno;
        struct stat there;
        if (done == 0) answer = 1;
        else if (lstat(to, &there) == 0) answer = 0;
        else if (why == EXDEV) answer = -2;
        // Older systems and some disks do not know this kind of move.
        else if (why == ENOSYS || why == EINVAL) answer = move_without(from, to);
    }
    free(from);
    free(to);
    return answer;
}

// The rights that the folder was made with say it already.
int32_t vein_own_folder(const uint8_t *s, size_t n, uint32_t hidden) { (void)s; (void)n; (void)hidden; return 1; }

int32_t vein_land_new(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn) {
    char *from = path_of(f, fn), *to = path_of(t, tn);
    int32_t answer = -1;
    struct stat st;
    if (from && to && lstat(from, &st) == 0) {
        int closed = S_ISDIR(st.st_mode) && !(st.st_mode & S_IWUSR);
        if (closed) (void)!chmod(from, (st.st_mode & 07777) | S_IWUSR);
        answer = vein_move_new(f, fn, t, tn);
        if (closed) (void)!chmod(answer == 1 ? to : from, st.st_mode & 07777);
    }
    free(from);
    free(to);
    return answer;
}

static _Thread_local int t_closed;

static int loosen_one(const char *path, const struct stat *st, int kind, struct FTW *at) {
    (void)at;
    if (kind == FTW_DNR) t_closed++;
    if (kind == FTW_D || kind == FTW_DNR) (void)!chmod(path, (st->st_mode & 07777) | S_IRWXU);
    return 0;
}

int32_t vein_loosen(const uint8_t *s, size_t n) {
    char *path = path_of(s, n);
    int done = path ? 0 : -1;
    // Inside a closed folder that was just opened there can be another one.
    for (int round = 0; done == 0 && round < 200; round++) {
        t_closed = 0;
        done = nftw(path, loosen_one, 16, FTW_PHYS);
        if (t_closed == 0) break;
    }
    free(path);
    return done == 0;
}
