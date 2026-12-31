// The shortcut that opens Vein, through the desktop's portal (org.freedesktop.portal.GlobalShortcuts): the only way under Wayland, where no program sees
// keys that are not meant for it. The desktop asks the user, and the user can choose other keys there, so what is asked for here is only a wish.
// Everything happens on a thread of its own, which sleeps until the desktop or Vein has something to say.
#include "bus.h"
#include "../test_store.h"
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/eventfd.h>
#include <time.h>
#include <unistd.h>

// The desktop knows Vein by this name, for which there has to be a file app.vein.launcher.desktop in a folder for apps (scripts/linux-install.sh).
#define APP "app.vein.launcher"
#define PORTAL "org.freedesktop.portal.Desktop"
#define PORTAL_PATH "/org/freedesktop/portal/desktop"
#define ID "open"

enum { KEYS_MAX = 64, PATIENCE_MS = 60000, PAUSE_MS = 3000, TRIES_MAX = 3 };
static const BusPlace SHORTCUTS = { PORTAL, PORTAL_PATH, "org.freedesktop.portal.GlobalShortcuts" };
static const BusPlace REGISTRY = { PORTAL, PORTAL_PATH, "org.freedesktop.host.portal.Registry" };

// Up to READY one follows the other. NONE waits for another portal, PAUSE asks again by itself in a moment, and REFUSED only for other keys.
typedef enum { REGISTER, CREATE, LIST, BIND, READY, NONE, PAUSE, REFUSED } Step;

typedef struct {
    Bus bus;
    Step step;
    uint32_t awaited;
    int64_t until;
    int again, tries;
    char keys[KEYS_MAX + 1], owner[64], request[256], session[256];
} Desk;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static char g_keys[KEYS_MAX + 1];
// 1 asked for or given, 0 not to be had now, -1 the user said no.
static int g_wake = -1, g_running, g_offered = 1;

static int64_t now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000; }

static void go(Desk *d, Step step) {
    d->step = step;
    if (step == READY) d->tries = 0;
    d->until = step < BIND ? now_ms() + PATIENCE_MS : step == PAUSE ? now_ms() + PAUSE_MS : 0;
    pthread_mutex_lock(&g_lock);
    int offered = step == REFUSED ? -1 : step != NONE, news = g_offered != offered;
    g_offered = offered;
    pthread_mutex_unlock(&g_lock);
    if (news) vein_post(EV_WORK);
}

// A name for the answer to one request. The portal answers with a signal from an object that is called after it.
static void name_request(Desk *d, Letter *l) {
    static unsigned count;
    char token[32], own[64];
    snprintf(token, sizeof token, "vein_%u", ++count);
    snprintf(own, sizeof own, "%s", d->bus.own + 1);
    for (char *c = own; *c; c++) if (*c == '.') *c = '_';
    snprintf(d->request, sizeof d->request, PORTAL_PATH "/request/%s/%s", own, token);
    put_pair(l, "handle_token", token);
    if (d->step == CREATE) put_pair(l, "session_handle_token", token);
}

static void ask(Desk *d, Step step) {
    static const char *const member[] = { "Register", "CreateSession", "ListShortcuts", "BindShortcuts" };
    static const char *const shape[] = { "sa{sv}", "a{sv}", "oa{sv}", "oa(sa{sv})sa{sv}" };
    Letter l = { .at = 0 };
    go(d, step);
    if (step == REGISTER) put_text(&l, APP);
    if (step == LIST || step == BIND) put_text(&l, d->session);
    if (step == BIND) {
        List all = put_list(&l, 8);
        put_text(&l, ID);
        List facts = put_list(&l, 8);
        put_pair(&l, "description", "Open Vein");
        put_pair(&l, "preferred_trigger", d->keys);
        end_list(&l, facts);
        end_list(&l, all);
        // The window that it is asked for. There is none.
        put_text(&l, "");
    }
    List options = put_list(&l, 8);
    if (step != REGISTER) name_request(d, &l);
    end_list(&l, options);
    d->awaited = bus_send(&d->bus, step == REGISTER ? &REGISTRY : &SHORTCUTS, member[step], 0, shape[step], &l);
    if (!d->awaited) go(d, NONE);
}

static void begin(Desk *d) {
    d->session[0] = d->request[0] = d->owner[0] = 0;
    // Has to be the first thing that the portal hears. Older ones do not know it, and it does no harm there.
    ask(d, REGISTER);
}

// After something went away that was there. Not for ever: a portal that ends whenever it is asked would be started again and again.
static void once_more(Desk *d) { d->session[0] = d->request[0] = 0; go(d, d->tries++ < TRIES_MAX ? PAUSE : NONE); }

// Whether the shortcut is in a list a(sa{sv}).
static int is_listed(Look *k) {
    int found = 0;
    for (size_t end = look_list(k, 8); !k->bad && k->at < end;) {
        while (k->at % 8) k->at++;
        found |= !strcmp(look_text(k), ID);
        look_past(k, "a{sv}", 0);
    }
    return found && !k->bad;
}

static void answered(Desk *d, const Mail *m) {
    Look k = look_into(m);
    uint32_t code = look_number(&k);
    int listed = 0;
    for (size_t end = look_list(&k, 8); !k.bad && k.at < end;) {
        while (k.at % 8) k.at++;
        const char *key = look_text(&k);
        Look value = k;
        look_past(&k, "v", 0);
        if (k.bad) break;
        const char *shape = look_shape(&value);
        if (!strcmp(key, "session_handle") && (!strcmp(shape, "s") || !strcmp(shape, "o"))) snprintf(d->session, sizeof d->session, "%s", look_text(&value));
        if (!strcmp(key, "shortcuts") && !strcmp(shape, "a(sa{sv})")) listed = is_listed(&value);
    }
    d->request[0] = 0;
    if (k.bad) { go(d, NONE); return; }
    // Asking for one that is known already can open a window on older desktops. Others only know it after they were asked.
    if (d->step == CREATE) { if (code == 0 && d->session[0] == '/') ask(d, LIST); else go(d, NONE); }
    else if (d->step == LIST) { if (code == 0 && listed && !d->again) go(d, READY); else ask(d, BIND); }
    else if (d->step == BIND) go(d, code == 0 && listed ? READY : code < 2 ? REFUSED : NONE);
}

static void owner_changed(Desk *d, const Mail *m) {
    Look k = look_into(m);
    const char *name = look_text(&k);
    look_text(&k);
    const char *now = look_text(&k);
    if (k.bad || strcmp(name, PORTAL) != 0 || d->step == REFUSED) return;
    if (!now[0]) { if (d->step != NONE) once_more(d); return; }
    // The first call can be what starts the portal, and then this is no news.
    if (d->step == NONE || d->step == PAUSE || (d->owner[0] && strcmp(d->owner, now) != 0)) begin(d);
}

static void heard(Desk *d, const Mail *m) {
    if (m->kind == BUS_ANSWER || m->kind == BUS_TROUBLE) {
        if (!d->awaited || m->answers != d->awaited) return;
        d->awaited = 0;
        if (m->sender[0] == ':') snprintf(d->owner, sizeof d->owner, "%.63s", m->sender);
        if (d->step == REGISTER) ask(d, CREATE);
        else if (m->kind == BUS_TROUBLE && d->step == LIST) ask(d, BIND);
        else if (m->kind == BUS_TROUBLE && d->step < READY) go(d, NONE);
        return;
    }
    if (m->kind != BUS_SIGNAL) return;
    if (!strcmp(m->sender, BUS_ITSELF.name)) { if (!strcmp(m->member, "NameOwnerChanged") && !strcmp(m->shape, "sss")) owner_changed(d, m); return; }
    // Any program can send a signal to any other.
    if (!d->owner[0] || strcmp(m->sender, d->owner) != 0) return;
    if (!strcmp(m->member, "Response")) { if (d->request[0] && !strcmp(m->path, d->request) && !strcmp(m->shape, "ua{sv}")) answered(d, m); return; }
    if (!d->session[0]) return;
    if (!strcmp(m->member, "Closed")) { if (!strcmp(m->path, d->session)) once_more(d); return; }
    if (strcmp(m->member, "Activated") != 0 || strcmp(m->face, SHORTCUTS.face) != 0 || strncmp(m->shape, "os", 2) != 0) return;
    Look k = look_into(m);
    int own = !strcmp(look_text(&k), d->session);
    if (own && !strcmp(look_text(&k), ID)) vein_post(EV_TOGGLE);
}

static void listen_to(Desk *d, const char *rule) {
    Letter l = { .at = 0 };
    put_text(&l, rule);
    bus_send(&d->bus, &BUS_ITSELF, "AddMatch", BUS_NO_ANSWER, "s", &l);
}

// Whether install.sh gave the desktop a shortcut of its own for Vein. Then one press would open and close it.
static int has_own(void) {
    char said[4096];
    Ask a = { .out = said, .room = sizeof said, .limit_ms = 2000 };
    if (vein_ask((char *[]){ "gsettings", "get", "org.gnome.settings-daemon.plugins.media-keys", "custom-keybindings", NULL }, &a) == 0 && strstr(said, "/custom-keybindings/vein/'")) return 1;
    return vein_ask((char *[]){ "gsettings", "get", "org.cinnamon.desktop.keybindings", "custom-list", NULL }, &a) == 0 && strstr(said, "'vein'");
}

static void open_desk(Desk *d) {
    if (has_own() || !bus_open(&d->bus, 5)) { go(d, NONE); return; }
    listen_to(d, "type='signal',sender='" PORTAL "',interface='org.freedesktop.portal.Request',member='Response'");
    listen_to(d, "type='signal',sender='" PORTAL "',interface='org.freedesktop.portal.Session',member='Closed'");
    listen_to(d, "type='signal',sender='" PORTAL "',interface='org.freedesktop.portal.GlobalShortcuts',member='Activated'");
    listen_to(d, "type='signal',sender='org.freedesktop.DBus',member='NameOwnerChanged',arg0='" PORTAL "'");
    begin(d);
}

// Goes on until Vein wants other keys. Closing the connection is what gives the shortcut back.
static void serve(Desk *d) {
    for (;;) {
        int64_t left = d->until ? d->until - now_ms() : -1;
        struct pollfd on[2] = { { g_wake, POLLIN, 0 }, { d->bus.fd, POLLIN, 0 } };
        int got = poll(on, 2, d->until && left < 0 ? 0 : (int)left);
        if (got < 0 && errno != EINTR) return;
        if (got > 0 && on[0].revents) return;
        if (got > 0 && on[1].revents) {
            Mail m;
            // Without the bus the session is over.
            if (!bus_read(&d->bus, &m)) { bus_close(&d->bus); go(d, NONE); continue; }
            heard(d, &m);
            bus_forget(&m);
        }
        if (d->until && now_ms() >= d->until) { if (d->step == PAUSE) begin(d); else go(d, NONE); }
    }
}

static void *watcher(void *none) {
    (void)none;
    for (int again = 0;; again = 1) {
        Desk d = { .bus = { .fd = -1 }, .again = again };
        eventfd_t junk;
        pthread_mutex_lock(&g_lock);
        eventfd_read(g_wake, &junk);
        memcpy(d.keys, g_keys, sizeof d.keys);
        if (!d.keys[0]) g_running = 0;
        pthread_mutex_unlock(&g_lock);
        if (!d.keys[0]) return NULL;
        open_desk(&d);
        serve(&d);
        bus_close(&d.bus);
    }
}

// Asked again with the same keys it only tells what is known by now, and EV_WORK comes when that changes. Without keys it gives the shortcut back.
int32_t vein_desk_shortcut(const uint8_t *keys, size_t n) {
    const char *bus = getenv("DBUS_SESSION_BUS_ADDRESS"), *run = getenv("XDG_RUNTIME_DIR");
    if (vein_test_mode() || n > KEYS_MAX || (n && !keys) || ((!bus || !bus[0]) && (!run || !run[0]))) return 0;
    for (size_t i = 0; i < n; i++) if (!keys[i] || (!strchr("+_-", keys[i]) && !((keys[i] | 32) >= 'a' && (keys[i] | 32) <= 'z') && !(keys[i] >= '0' && keys[i] <= '9'))) return 0;
    pthread_mutex_lock(&g_lock);
    int same = strlen(g_keys) == n && (n == 0 || memcmp(g_keys, keys, n) == 0), answer = 1;
    if (same) answer = n == 0 ? 1 : g_offered;
    else {
        if (g_wake < 0) g_wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
        memset(g_keys, 0, sizeof g_keys);
        if (n) memcpy(g_keys, keys, n);
        g_offered = 1;
        pthread_t thread;
        if (g_running) eventfd_write(g_wake, 1);
        else if (n && g_wake >= 0 && pthread_create(&thread, NULL, watcher, NULL) == 0) { pthread_detach(thread); g_running = 1; }
        else if (n) { g_keys[0] = 0; answer = 0; }
    }
    pthread_mutex_unlock(&g_lock);
    return answer;
}
