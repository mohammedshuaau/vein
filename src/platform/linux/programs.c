// Running the desktop's helper programs, never through a shell. Everything here has a time limit, hands no open files to others, and waits for
// what it started.
#include "vein_linux.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int64_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void become(char *const argv[]) {
    // Vein ignores this signal, and a program that inherits that can go on for ever after its reader is gone.
    signal(SIGPIPE, SIG_DFL);
    signal(SIGCHLD, SIG_DFL);
    execvp(argv[0], argv);
}

int vein_ask(char *const argv[], Ask *a) {
    int in[2] = {-1, -1}, out[2] = {-1, -1}, err[2] = {-1, -1};
    a->got = 0;
    a->complained = 0;
    if (a->room) a->out[0] = 0;
    if (pipe2(in, O_CLOEXEC) != 0 || pipe2(out, O_CLOEXEC) != 0 || pipe2(err, O_CLOEXEC) != 0) goto none;
    pid_t vein = getpid(), pid = fork();
    if (pid < 0) goto none;
    if (pid == 0) {
        dup2(in[0], 0); dup2(out[1], 1); dup2(err[1], 2);
        // A window that asks for something has no use once Vein is gone. It might have gone before this line.
        if (a->over) { prctl(PR_SET_PDEATHSIG, SIGKILL); if (getppid() != vein) _exit(127); }
        become(argv);
        _exit(127);
    }
    close(in[0]); close(out[1]); close(err[1]);
    fcntl(in[1], F_SETFL, O_NONBLOCK);
    int64_t end = now_ms() + a->limit_ms;
    size_t sent = 0;
    if (a->sent == 0) { close(in[1]); in[1] = -1; }
    int open_ends = 2, late = 0;
    while (open_ends > 0) {
        int64_t left = end - now_ms();
        if (left <= 0 || (a->over && a->over())) { late = 1; break; }
        if (a->over && left > 500) left = 500;
        struct pollfd on[3] = { { out[0], POLLIN, 0 }, { err[0], POLLIN, 0 }, { in[1], POLLOUT, 0 } };
        if (poll(on, 3, (int)left) < 0) { if (errno == EINTR) continue; late = 1; break; }
        if (on[2].revents) {
            ssize_t w = write(in[1], a->input + sent, a->sent - sent);
            if (w > 0) sent += (size_t)w;
            if ((w < 0 && errno != EAGAIN && errno != EINTR) || sent == a->sent) { close(in[1]); in[1] = -1; }
        }
        for (int i = 0; i < 2; i++) {
            if (!on[i].revents) continue;
            char junk[512];
            size_t space = i == 0 && a->room > a->got + 1 ? a->room - 1 - a->got : 0;
            ssize_t r = read(on[i].fd, space ? a->out + a->got : junk, space ? space : sizeof junk);
            if (!space) explicit_bzero(junk, sizeof junk);
            if (r > 0) { if (i == 1) a->complained = 1; else if (space) a->got += (size_t)r; }
            else if (r == 0 || (errno != EINTR && errno != EAGAIN)) { int *own = i == 0 ? &out[0] : &err[0]; close(*own); *own = -1; open_ends--; }
        }
    }
    if (in[1] >= 0) close(in[1]);
    if (out[0] >= 0) close(out[0]);
    if (err[0] >= 0) close(err[0]);
    int st = 0;
    if (!late) {
        pid_t over = 0;
        while ((over = waitpid(pid, &st, WNOHANG)) == 0 && now_ms() < end) usleep(2000);
        // Somebody else took the answer away, so nobody knows it. That must never look like a yes.
        if (over < 0) return -1;
        late = over == 0;
    }
    if (late) { kill(pid, SIGKILL); waitpid(pid, &st, 0); }
    if (a->room) a->out[a->got] = 0;
    return !late && WIFEXITED(st) ? WEXITSTATUS(st) : -1;
none:
    for (int i = 0; i < 2; i++) { if (in[i] >= 0) close(in[i]); if (out[i] >= 0) close(out[i]); if (err[i] >= 0) close(err[i]); }
    return -1;
}

int vein_has(const char *program) {
    const char *path = getenv("PATH");
    char full[1024];
    for (const char *p = path; p && *p;) {
        size_t n = strcspn(p, ":");
        int len = n > 0 && n < 900 ? snprintf(full, sizeof full, "%.*s/%s", (int)n, p, program) : -1;
        if (len > 0 && (size_t)len < sizeof full && access(full, X_OK) == 0) return 1;
        p += n + (p[n] == ':');
    }
    return 0;
}

// Starts a program that goes on by itself. It is handed to the system, so nothing is left behind when it ends. 0 when it could not be started.
int32_t vein_spawn_argv(char *const argv[]) {
    int told[2];
    if (pipe2(told, O_CLOEXEC) != 0) return 0;
    pid_t pid = fork();
    if (pid == 0) {
        pid_t own = fork();
        if (own != 0) _exit(own < 0 ? 1 : 0);
        int nothing = open("/dev/null", O_RDWR | O_CLOEXEC);
        if (nothing >= 0) { dup2(nothing, 0); dup2(nothing, 1); dup2(nothing, 2); }
        setsid();
        become(argv);
        // Only a program that did not start gets here.
        ssize_t w = write(told[1], "x", 1);
        (void)w;
        _exit(127);
    }
    close(told[1]);
    int st = 0;
    if (pid > 0) waitpid(pid, &st, 0);
    char c;
    ssize_t r = pid > 0 ? read(told[0], &c, 1) : 1;
    close(told[0]);
    return pid > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0 && r == 0;
}
