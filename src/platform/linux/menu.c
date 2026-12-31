// Whether the desktop is dark, what has to be set at the start, and what stands for the icon that Linux does not have.
#include "vein_linux.h"
#include <fcntl.h>
#include <pthread.h>
#include <errno.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

// Dark until the desktop says something else. Written by the thread below.
static atomic_int g_dark = 1;

static void take_scheme(const char *said) {
    int dark = strstr(said, "prefer-dark") != NULL;
    if ((strstr(said, "default") || strstr(said, "prefer-light") || dark) && atomic_exchange(&g_dark, dark) != dark) vein_post(EV_LOOK);
}

// The desktop's own program tells of each change, so nobody has to look. It ends with Vein.
static void *follow_scheme(void *unused) {
    (void)unused;
    static char *const now[] = { "gsettings", "get", "org.gnome.desktop.interface", "color-scheme", NULL };
    static char *const later[] = { "gsettings", "monitor", "org.gnome.desktop.interface", "color-scheme", NULL };
    char said[256];
    Ask a = { .out = said, .room = sizeof said, .limit_ms = 5000 };
    if (vein_ask(now, &a) != 0) return NULL;
    take_scheme(said);
    int out[2];
    if (pipe2(out, O_CLOEXEC) != 0) return NULL;
    pid_t parent = getpid(), pid = fork();
    if (pid == 0) {
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (getppid() != parent) _exit(1);
        dup2(out[1], 1);
        signal(SIGPIPE, SIG_DFL);
        execvp(later[0], later);
        _exit(127);
    }
    close(out[1]);
    // Not with `fgets`: it holds its file while it waits, and the end of a program waits for every file, so Vein would never end.
    size_t have = 0;
    for (ssize_t got; pid > 0 && ((got = read(out[0], said + have, sizeof said - 1 - have)) > 0 || (got < 0 && errno == EINTR));) {
        if (got < 0) continue;
        have += (size_t)got;
        said[have] = 0;
        char *end = strrchr(said, '\n');
        if (!end) { if (have == sizeof said - 1) have = 0; continue; }
        *end = 0;
        // Only the last word counts when several came at once.
        char *last = strrchr(said, '\n');
        take_scheme(last ? last + 1 : said);
        have = strlen(end + 1);
        memmove(said, end + 1, have + 1);
    }
    close(out[0]);
    if (pid > 0) waitpid(pid, NULL, 0);
    return NULL;
}

void vein_start(void) {
    // A helper that is not installed closes its pipe at once. Writing to it must fail, not end Vein.
    signal(SIGPIPE, SIG_IGN);
    // Whoever started Vein can have switched this off, and then nobody hears how a helper ended.
    signal(SIGCHLD, SIG_DFL);
    pthread_t thread;
    if (pthread_create(&thread, NULL, follow_scheme, NULL) == 0) pthread_detach(thread);
}

uint32_t vein_is_dark(void) {
    const char *theme = getenv("GTK_THEME");
    if (theme && *theme) return strcasestr(theme, "dark") != NULL;
    return (uint32_t)atomic_load(&g_dark);
}

// There is no icon to write beside.
int32_t vein_set_menu_text(const uint8_t *text, uint64_t len) { (void)text; (void)len; return 0; }

int32_t vein_set_menu_lines(const uint8_t *text, uint64_t len, uint32_t gen) { (void)text; (void)len; (void)gen; return 0; }

uint32_t vein_menu_picked(void) { return 0; }

int32_t vein_show_icon(uint32_t on) { (void)on; return 0; }

int32_t vein_set_menu_icon(const uint8_t *icon, uint64_t len) { (void)icon; (void)len; return 1; }

uint64_t vein_open_url_get(uint8_t *out, uint64_t cap) { (void)out; (void)cap; return 0; }
