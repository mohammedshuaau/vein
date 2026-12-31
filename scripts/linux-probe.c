// Checks the native parts for Linux that no window is needed for: helper programs, open at login, the second start, secrets and speech.
// Built and run by scripts/test-native-linux.py, in a home and on a message bus of its own.
#include "../src/platform/linux/vein_linux.h"
// Their own functions are checked too, so these come as a whole.
#include "../src/platform/linux/media.c"
#include "../src/platform/linux/workspace.c"
#include <dirent.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

uint32_t vein_login(uint32_t want);
int32_t vein_only(const uint8_t *s, size_t n);
uint32_t vein_next(void);
void vein_start(void);
uint32_t vein_is_dark(void);
uint32_t vein_reader_on(void);
int32_t vein_say(const uint8_t *words, size_t n);
int32_t vein_secret_set(const uint8_t *a, size_t an, const uint8_t *v, size_t vn);
uint64_t vein_secret_get(const uint8_t *a, size_t an, uint8_t *out, size_t room);
int32_t vein_secret_missing(const uint8_t *a, size_t an);
int32_t vein_secret_del(const uint8_t *a, size_t an);

#define T(s) (const uint8_t *)(s), strlen(s)
static int bad;
static void check(const char *what, int ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) bad = 1; fflush(stdout); }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static int handles(void) { int n = 0; DIR *d = opendir("/proc/self/fd"); while (d && readdir(d)) n++; if (d) closedir(d); return n; }

static void programs(void) {
    char out[16];
    int before = handles();
    Ask a = { .out = out, .room = sizeof out, .limit_ms = 3000 };
    check("a program answers", vein_ask((char *[]){ "echo", "orchid", NULL }, &a) == 0 && !strcmp(out, "orchid\n") && !a.complained);
    check("a long answer is cut and closed", vein_ask((char *[]){ "seq", "1", "100000", NULL }, &a) == 0 && a.got == 15 && out[15] == 0);
    check("how it ended is told", vein_ask((char *[]){ "sh", "-c", "echo no >&2; exit 7", NULL }, &a) == 7 && a.complained && a.got == 0);
    check("one that is not there", vein_ask((char *[]){ "vein-no-such-program", NULL }, &a) != 0);
    Ask in = { .out = out, .room = sizeof out, .input = (const uint8_t *)"secret", .sent = 6, .limit_ms = 3000 };
    check("what it is given arrives", vein_ask((char *[]){ "cat", NULL }, &in) == 0 && !strcmp(out, "secret"));
    size_t much = 4 << 20;
    uint8_t *many = calloc(1, much);
    Ask deaf = { .input = many, .sent = much, .limit_ms = 3000 };
    check("one that does not listen", vein_ask((char *[]){ "true", NULL }, &deaf) == 0);
    free(many);
    double began = now();
    Ask slow = { .limit_ms = 300 };
    check("one that hangs is stopped", vein_ask((char *[]){ "sleep", "30", NULL }, &slow) == -1 && now() - began < 2);
    began = now();
    check("a program is started and left alone", vein_spawn_argv((char *[]){ "sleep", "1", NULL }) == 1 && now() - began < 0.8);
    check("a start that fails is told", vein_spawn_argv((char *[]){ "vein-no-such-program", NULL }) == 0);
    check("nothing is left behind", waitpid(-1, NULL, WNOHANG) == -1 && handles() == before);
}

static void second_start(void) {
    char lock[600];
    snprintf(lock, sizeof lock, "%s/vein.lock", getenv("HOME"));
    check("the first one runs", vein_only(T(lock)) == 1);
    while (vein_next()) {}
    pid_t other = fork();
    if (other == 0) _exit(vein_only(T(lock)) == 0 ? 0 : 1);
    int st = 1, opened = 0;
    waitpid(other, &st, 0);
    for (int i = 0; i < 100 && !opened; i++) { if (vein_next() == EV_OPEN) opened = 1; usleep(10000); }
    check("the second one ends and opens the first", st == 0 && opened);
}

static void secrets(void) {
    uint8_t out[100];
    check("no secret at first", vein_secret_missing(T("probe")) == 1);
    check("a secret is kept", vein_secret_set(T("probe"), T("orchid")) == 1 && vein_secret_missing(T("probe")) == 0);
    check("and read again", vein_secret_get(T("probe"), out, sizeof out) == 6 && !memcmp(out, "orchid", 6));
    check("another name is not there", vein_secret_missing(T("probe2")) == 1);
    check("and gone when deleted", vein_secret_del(T("probe")) == 1 && vein_secret_missing(T("probe")) == 1 && vein_secret_get(T("probe"), out, sizeof out) == 0);
    check("a secret is kept again", vein_secret_set(T("probe"), T("orchid")) == 1);
    // While it is locked, the desktop would ask for the password. Vein must never take that for a key that does not exist.
    char *const lock[] = { "gdbus", "call", "--session", "--dest", "org.freedesktop.secrets", "--object-path", "/org/freedesktop/secrets", "--method", "org.freedesktop.Secret.Service.Lock",
        "['/org/freedesktop/secrets/collection/login']", NULL };
    Ask a = { .limit_ms = 3000 };
    check("the keychain is locked", vein_ask(lock, &a) == 0);
    check("a locked secret is not called missing", vein_secret_missing(T("probe")) == 0);
    check("nothing is called missing while it is locked", vein_secret_missing(T("probe2")) == 0);
    int gone = vein_secret_del(T("probe")) == 1;
    check("and deleting it tells the truth", gone == (vein_secret_missing(T("probe")) == 1));
}

static int there(const char *path) { return access(path, F_OK) == 0; }
static void put(const char *path) { FILE *f = fopen(path, "w"); if (f) { fputs("x", f); fclose(f); } }

static void files(void) {
    check("the working folder", chdir(getenv("HOME")) == 0 && mkdir("in", 0755) == 0 && mkdir("in/applications", 0755) == 0 && mkdir(".local", 0755) == 0 && mkdir(".local/share", 0755) == 0 && mkdir(".local/share/applications", 0755) == 0);
    put("one"); put("two");
    check("a move without help of the system", move_without("one", "three") == 1 && !there("one") && there("three"));
    check("takes no place that is taken", move_without("three", "two") == 0 && there("three"));
    check("and says when there is nothing", move_without("none", "four") == -1);
    char path[600];
    snprintf(path, sizeof path, "%s/.local/share/applications/a.desktop", getenv("HOME")); put(path);
    check("an app in a folder for apps", is_installed_app(path));
    snprintf(path, sizeof path, "%s/in/applications/a.desktop", getenv("HOME")); put(path);
    check("a download that calls its folder so is only a file", !is_installed_app(path));
    snprintf(path, sizeof path, "%s/in", getenv("HOME")); setenv("XDG_DATA_DIRS", path, 1);
    snprintf(path, sizeof path, "%s/in/applications/a.desktop", getenv("HOME"));
    check("unless the desktop names it", is_installed_app(path));
    snprintf(path, sizeof path, "%s/in/a.desktop", getenv("HOME")); put(path);
    check("one in another folder is only a file", !is_installed_app(path) && !is_installed_app("https://x.example/applications/a.desktop") && !is_installed_app("/applications/none.desktop"));
}

int main(int count, char **words) {
    // As Vein has it.
    signal(SIGPIPE, SIG_IGN);
    const char *part = count > 1 ? words[1] : "";
    if (!strcmp(part, "programs")) programs();
    else if (!strcmp(part, "files")) files();
    else if (!strcmp(part, "second")) second_start();
    else if (!strcmp(part, "login")) printf("%u\n", vein_login((uint32_t)atoi(words[2])));
    else if (!strcmp(part, "secrets")) secrets();
    // Ends while the desktop's program is still being listened to, which is when Vein ends too.
    else if (!strcmp(part, "look")) { vein_start(); int light = 0; for (int i = 0; i < 300 && !light; i++) { light = !vein_is_dark(); usleep(10000); } usleep(300000); printf("%s\n", light ? "light" : "dark"); }
    else if (!strcmp(part, "none")) check("without a keychain no secret is called missing", vein_secret_missing(T("probe")) == 0 && vein_secret_set(T("probe"), T("x")) == 0 && vein_secret_del(T("probe")) == 0);
    else if (!strcmp(part, "reader")) {
        // The first question only starts the look.
        vein_reader_on(); usleep(700000); printf("%u\n", vein_reader_on());
        for (int i = 2; i < count; i++) { double began = now(); vein_say(T(words[i])); if (now() - began > 0.05) { printf("waited\n"); bad = 1; } usleep(500000); }
    }
    return bad;
}
