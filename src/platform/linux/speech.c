// Speaking through Orca, the screen reader of Linux desktops. Blood does not tell Linux what is in its windows, but Orca also says what a program
// asks it to, over the desktop's own message bus (bus.c).
#include "bus.h"
#include <pthread.h>
#include <stdlib.h>
#include <time.h>

enum { WORDS_MAX = 4096 };

// The names that Orca's service has had: up to version 50, and after it.
static const BusPlace NAMES[] = {
    { "org.gnome.Orca.Service", "/org/gnome/Orca/Service", "org.gnome.Orca.Service" },
    { "org.gnome.Orca1.Service", "/org/gnome/Orca1/Service", "org.gnome.Orca1.Service" },
};

// Calls one method with a text. Its answer, or the beginning of it, as a number.
static uint32_t call(Bus *bus, const BusPlace *to, const char *method, const char *text) {
    Letter body = { .at = 0 };
    Mail m;
    put_text(&body, text);
    uint32_t said = 0;
    if (bus_ask(bus, to, method, "s", &body, &m)) { Look k = look_into(&m); said = look_number(&k); bus_forget(&m); }
    explicit_bzero(&body, sizeof body);
    return said;
}

// Which of the names is there, or NULL.
static const BusPlace *find_orca(Bus *bus) {
    for (int i = 0; i < 2; i++) if (call(bus, &BUS_ITSELF, "NameHasOwner", NAMES[i].name)) return &NAMES[i];
    return NULL;
}

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_news = PTHREAD_COND_INITIALIZER;
static char g_words[WORDS_MAX + 1];
static int g_waiting, g_look, g_there, g_running;

// The only one that talks to the bus. It sleeps until there is something to say, or somebody wants to know whether Orca runs.
static void *speaker(void *none) {
    (void)none;
    static char words[WORDS_MAX + 1];
    for (;;) {
        pthread_mutex_lock(&g_lock);
        while (!g_waiting && !g_look) pthread_cond_wait(&g_news, &g_lock);
        int say = g_waiting;
        if (say) { strcpy(words, g_words); explicit_bzero(g_words, sizeof g_words); }
        g_waiting = g_look = 0;
        pthread_mutex_unlock(&g_lock);
        Bus bus;
        const BusPlace *who = bus_open(&bus, 2) ? find_orca(&bus) : NULL;
        if (say && who) call(&bus, who, "PresentMessage", words);
        bus_close(&bus);
        explicit_bzero(words, sizeof words);
        pthread_mutex_lock(&g_lock);
        int news = g_there != (who != NULL);
        g_there = who != NULL;
        pthread_mutex_unlock(&g_lock);
        // So that what is on the screen now is said too.
        if (news) vein_post(EV_WORK);
    }
    return NULL;
}

static void begin(void) {
    if (g_running) return;
    pthread_t thread;
    if (pthread_create(&thread, NULL, speaker, NULL) == 0) { pthread_detach(thread); g_running = 1; }
}

// Asked at every turn of the loop, which only turns while something happens. Looking takes a moment and is done beside it, every few seconds at most.
uint32_t vein_reader_on(void) {
    if (getenv("VEIN_READER")) return 1;
    static time_t last;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    pthread_mutex_lock(&g_lock);
    if (last == 0 || now.tv_sec - last >= 5) { last = now.tv_sec; begin(); g_look = 1; pthread_cond_signal(&g_news); }
    uint32_t there = (uint32_t)g_there;
    pthread_mutex_unlock(&g_lock);
    return there;
}

// Newer words take the place of those that were not said yet.
int32_t vein_say(const uint8_t *words, size_t n) {
    if (!words || n == 0) return 0;
    if (n > WORDS_MAX) { n = WORDS_MAX; while (n > 0 && (words[n] & 0xC0) == 0x80) n--; }
    pthread_mutex_lock(&g_lock);
    memcpy(g_words, words, n);
    g_words[n] = 0;
    begin();
    g_waiting = 1;
    pthread_cond_signal(&g_news);
    pthread_mutex_unlock(&g_lock);
    return 1;
}
