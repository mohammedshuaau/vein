// Writes down what is said. A program of the desktop records it into a file that only the user can read, whisper.c reads that when the user is done, and
// then the file goes. It lies in the folder of the session, which most systems keep in memory.
#include "whisper.h"
#include "../test_store.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/eventfd.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MARK "vein-voice-"
#define FILE_NAME "words.wav"
// A tenth of a second, after the beginning of the file.
enum { LONGEST_MS = 300000, WORDS_ROOM = 65536, FOLDER_ROOM = 512, PATH_ROOM = FOLDER_ROOM + 16, SHORTEST = 44 + 3200, LAST_WORDS_MS = 3000 };
enum { ON = 1, FINISH = 0, THROW = 2 };

uint32_t vein_media_stop(uint32_t how);

// One time of speaking. It belongs to its thread, and what it says only counts while it is the newest.
typedef struct { Whisper whisper; int wake; _Atomic uint32_t how; } Run;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static Run *g_run;
// The answer of vein_spoken_words, or NULL.
static char *g_said;
static _Thread_local Run *t_run;

static int64_t now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000; }

static void say(const char *how, const char *words) {
    if (g_said) { explicit_bzero(g_said, strlen(g_said)); free(g_said); }
    g_said = NULL;
    if (how && asprintf(&g_said, "%s\n%s", how, words) < 0) g_said = NULL;
}

static int is_over(void) { return atomic_load(&t_run->how) == THROW || vein_media_stop(2); }

static const char *base(void) {
    const char *run = getenv("XDG_RUNTIME_DIR");
    return run && run[0] == '/' && strlen(run) < FOLDER_ROOM - 40 ? run : "/tmp";
}

// Removes the recordings of this process, or those that one left behind which is not there any more.
static void sweep(int own) {
    DIR *all = opendir(base());
    struct dirent *one;
    while (all && (one = readdir(all))) {
        if (strncmp(one->d_name, MARK, sizeof MARK - 1) != 0) continue;
        long pid = strtol(one->d_name + sizeof MARK - 1, NULL, 10);
        if (pid <= 0 || (own ? pid != getpid() : kill((pid_t)pid, 0) == 0 || errno != ESRCH)) continue;
        int folder = openat(dirfd(all), one->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (folder < 0) continue;
        unlinkat(folder, FILE_NAME, 0);
        close(folder);
        unlinkat(dirfd(all), one->d_name, AT_REMOVEDIR);
    }
    if (all) closedir(all);
}

static void sweep_own(void) { sweep(1); }

static pid_t start_recorder(int which, char *file) {
    char *const pipewire[] = { "pw-record", "--rate", "16000", "--channels", "1", "--format", "s16", file, NULL };
    char *const pulse[] = { "parecord", "--rate=16000", "--channels=1", "--format=s16le", "--file-format=wav", file, NULL };
    char *const alsa[] = { "arecord", "-q", "-f", "S16_LE", "-r", "16000", "-c", "1", "-t", "wav", file, NULL };
    char *const *argv = which == 0 ? pipewire : which == 1 ? pulse : alsa;
    if (!vein_has(argv[0])) return 0;
    pid_t vein = getpid(), pid = fork();
    if (pid != 0) return pid;
    // Nothing may go on listening once Vein is gone.
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    if (getppid() != vein) _exit(127);
    int nothing = open("/dev/null", O_RDWR | O_CLOEXEC);
    if (nothing >= 0) { dup2(nothing, 0); dup2(nothing, 1); dup2(nothing, 2); }
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, NULL);
    signal(SIGINT, SIG_DFL);
    signal(SIGPIPE, SIG_DFL);
    signal(SIGCHLD, SIG_DFL);
    umask(077);
    execvp(argv[0], argv);
    _exit(127);
}

// Waits for the end of a program or for `wake`, up to `end`. 1 when the program is over.
static int wait_for(pid_t pid, int wake, int64_t end) {
    int own = (int)syscall(SYS_pidfd_open, pid, 0), over = 0;
    for (;;) {
        pid_t got = waitpid(pid, NULL, WNOHANG);
        over = got == pid || (got < 0 && errno != EINTR);
        int64_t left = end - now_ms();
        if (over || left <= 0) break;
        // Only a kernel from before 2019 cannot tell when a program ends.
        if (own < 0 && left > 200) left = 200;
        struct pollfd on[2] = { { own, POLLIN, 0 }, { wake, POLLIN, 0 } };
        if (poll(on, 2, (int)left) > 0 && on[1].revents) break;
    }
    if (own >= 0) close(own);
    return over;
}

// 1 when something was recorded until the user was done, 0 when no program could.
static int record(Run *run, char *file) {
    int64_t end = now_ms() + LONGEST_MS;
    for (int which = 0; which < 3 && !is_over(); which++) {
        int64_t began = now_ms();
        pid_t pid = start_recorder(which, file);
        if (pid <= 0) continue;
        if (!wait_for(pid, run->wake, end)) {
            // With this they close their file as they should.
            kill(pid, SIGINT);
            if (!wait_for(pid, -1, now_ms() + LAST_WORDS_MS)) { kill(pid, SIGKILL); waitpid(pid, NULL, 0); }
            return 1;
        }
        // It gave up by itself. One that did so at once has no microphone, or belongs to a sound system that does not run here.
        if (now_ms() - began > 2000) return 1;
    }
    return 0;
}

static void *listen_and_write(void *with) {
    Run *run = t_run = with;
    char folder[FOLDER_ROOM], file[PATH_ROOM], *words = calloc(1, WORDS_ROOM);
    const char *how = "bad", *text = "The recording could not be kept. Is the disk full?";
    snprintf(folder, sizeof folder, "%s/" MARK "%ld-XXXXXX", base(), (long)getpid());
    if (words && mkdtemp(folder)) {
        snprintf(file, sizeof file, "%s/" FILE_NAME, folder);
        struct stat st;
        if (!record(run, file)) text = "Nothing could be recorded. Is a microphone connected?";
        else if (stat(file, &st) != 0 || st.st_size < SHORTEST) { how = "done"; text = ""; }
        else if (whisper_read(&run->whisper, file, words, WORDS_ROOM, is_over)) { how = "done"; text = words; }
        else text = "whisper.cpp could not read the recording. The speech model may not fit it.";
        unlink(file);
        rmdir(folder);
    }
    pthread_mutex_lock(&g_lock);
    int counts = g_run == run;
    if (counts) { say(how, text); g_run = NULL; }
    close(run->wake);
    free(run);
    pthread_mutex_unlock(&g_lock);
    if (words) { explicit_bzero(words, WORDS_ROOM); free(words); }
    if (counts) vein_post(EV_SPOKEN);
    return NULL;
}

static int32_t start(const uint8_t *language, size_t n) {
    static int cares;
    const char *why = NULL;
    Run *run = calloc(1, sizeof *run);
    if (!run) return 0;
    int32_t can = -2;
    if (!vein_has("pw-record") && !vein_has("parecord") && !vein_has("arecord")) why = "Dictation needs a program that records: pw-record, parecord or arecord.";
    else can = whisper_find(language, n, &run->whisper, &why);
    if (can != 1) { say("bad", why); free(run); return can; }
    sweep(0);
    if (!cares) cares = atexit(sweep_own) == 0;
    run->how = ON;
    run->wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    pthread_t thread;
    if (run->wake < 0 || pthread_create(&thread, NULL, listen_and_write, run) != 0) {
        if (run->wake >= 0) close(run->wake);
        free(run);
        return 0;
    }
    pthread_detach(thread);
    g_run = run;
    say("on", "");
    return 1;
}

int32_t vein_dictate(uint32_t how, const uint8_t *language, size_t n) {
    if (vein_test_mode()) return -2;
    int32_t answer = 1;
    pthread_mutex_lock(&g_lock);
    if (how == ON) answer = g_run ? 0 : start(language, n);
    else if (g_run) {
        atomic_store(&g_run->how, how == THROW ? THROW : FINISH);
        eventfd_write(g_run->wake, 1);
        if (how == THROW) g_run = NULL;
    } else if (how != THROW) answer = 0;
    // Vein asks for this at every start too. A recording is left behind when it could not end in order.
    if (how == THROW) { say(NULL, NULL); sweep(0); }
    pthread_mutex_unlock(&g_lock);
    return answer;
}

uint64_t vein_spoken_words(uint8_t *out, uint64_t room) {
    pthread_mutex_lock(&g_lock);
    uint64_t n = g_said ? strlen(g_said) : 0;
    if (out && n > 0) memcpy(out, g_said, n < room ? n : (size_t)room);
    pthread_mutex_unlock(&g_lock);
    return n;
}
