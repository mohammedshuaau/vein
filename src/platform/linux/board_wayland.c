// The clipboard of Wayland desktops that let a clipboard program see it: KDE, Sway, Hyprland and others. They speak one of two protocols
// with different names and the same shape, ext-data-control and the older wlr-data-control. Both are written down here, so nothing is generated.
#include "board.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wayland-client.h>

enum { MANAGER_SOURCE, MANAGER_DEVICE, MANAGER_END };
enum { DEVICE_SELECT, DEVICE_END };
enum { SOURCE_OFFER, SOURCE_END };
enum { OFFER_RECEIVE, OFFER_END };

typedef struct { struct wl_interface manager, device, source, offer; } Protocol;
static const struct wl_interface *kNone[2];

#define PROTOCOL(p, prefix) \
    static Protocol p; \
    static const struct wl_interface *p##_source_new[] = { &p.source }, *p##_device_new[] = { &p.device, &wl_seat_interface }; \
    static const struct wl_interface *p##_a_source[] = { &p.source }, *p##_a_offer[] = { &p.offer }; \
    static const struct wl_message p##_manager_asks[] = { { "create_data_source", "n", p##_source_new }, { "get_data_device", "no", p##_device_new }, { "destroy", "", kNone } }; \
    static const struct wl_message p##_device_asks[] = { { "set_selection", "?o", p##_a_source }, { "destroy", "", kNone }, { "set_primary_selection", "?o", p##_a_source } }; \
    static const struct wl_message p##_device_tells[] = { { "data_offer", "n", p##_a_offer }, { "selection", "?o", p##_a_offer }, { "finished", "", kNone }, { "primary_selection", "?o", p##_a_offer } }; \
    static const struct wl_message p##_source_asks[] = { { "offer", "s", kNone }, { "destroy", "", kNone } }; \
    static const struct wl_message p##_source_tells[] = { { "send", "sh", kNone }, { "cancelled", "", kNone } }; \
    static const struct wl_message p##_offer_asks[] = { { "receive", "sh", kNone }, { "destroy", "", kNone } }; \
    static const struct wl_message p##_offer_tells[] = { { "offer", "s", kNone } }; \
    static Protocol p = { \
        { prefix "_manager_v1", 1, 3, p##_manager_asks, 0, NULL }, { prefix "_device_v1", 1, 3, p##_device_asks, 4, p##_device_tells }, \
        { prefix "_source_v1", 1, 2, p##_source_asks, 2, p##_source_tells }, { prefix "_offer_v1", 1, 2, p##_offer_asks, 1, p##_offer_tells } };

PROTOCOL(ext, "ext_data_control")
PROTOCOL(wlr, "zwlr_data_control")

typedef struct { struct wl_proxy *proxy; uint32_t kinds; char names[AS_COUNT][48]; } Offer;
typedef struct { struct wl_proxy *proxy; Own *own; } Source;

static struct wl_display *g_way;
static struct wl_registry *g_registry;
static struct wl_seat *g_seat;
static struct wl_proxy *g_manager, *g_device;
static const Protocol *g_speaks;
static uint32_t g_manager_id;
static Offer *g_offer;
static Source *g_source;
static int g_changed, g_on, g_over;

static void drop_offer(Offer *o) {
    if (!o) return;
    wl_proxy_marshal_flags(o->proxy, OFFER_END, NULL, 1, WL_MARSHAL_FLAG_DESTROY);
    free(o);
}

static void offer_named(void *data, struct wl_proxy *proxy, const char *name) {
    (void)proxy;
    Offer *o = data;
    int as = board_kind(name, strlen(name));
    if (as >= AS_COUNT || HAS(o->kinds, as) || strlen(name) >= sizeof o->names[0]) return;
    strcpy(o->names[as], name);
    o->kinds |= 1u << as;
}
static void (*const kOfferTells[])(void) = { (void (*)(void))offer_named };

static void device_offer(void *data, struct wl_proxy *device, struct wl_proxy *proxy) {
    (void)data; (void)device;
    Offer *o = calloc(1, sizeof *o);
    if (!o) { wl_proxy_marshal_flags(proxy, OFFER_END, NULL, 1, WL_MARSHAL_FLAG_DESTROY); return; }
    o->proxy = proxy;
    wl_proxy_add_listener(proxy, (void (**)(void))kOfferTells, o);
}
static void device_selection(void *data, struct wl_proxy *device, struct wl_proxy *proxy) {
    (void)data; (void)device;
    Offer *o = proxy ? wl_proxy_get_user_data(proxy) : NULL;
    if (o == g_offer) return;
    drop_offer(g_offer);
    g_offer = o;
    // A picture of what is there already comes when Vein starts, and Vein's own copies come back too.
    if (o && g_on && !HAS(o->kinds, AS_OWN)) g_changed = 1;
}
static void device_finished(void *data, struct wl_proxy *device) { (void)data; (void)device; g_over = 1; }
// What is selected with the mouse is not a copy.
static void device_primary(void *data, struct wl_proxy *device, struct wl_proxy *proxy) {
    (void)data; (void)device;
    Offer *o = proxy ? wl_proxy_get_user_data(proxy) : NULL;
    if (o && o != g_offer) drop_offer(o);
}
static void (*const kDeviceTells[])(void) = { (void (*)(void))device_offer, (void (*)(void))device_selection, (void (*)(void))device_finished, (void (*)(void))device_primary };

static void drop_source(Source *s) {
    if (!s) return;
    wl_proxy_marshal_flags(s->proxy, SOURCE_END, NULL, 1, WL_MARSHAL_FLAG_DESTROY);
    board_own_free(s->own);
    free(s);
}

// What programs that paste are still being given. A slow one must not hold up the others, so each gets what it takes and is looked at again.
enum { GIVE_MOST = 16 };
typedef struct { int fd; Own *own; const Bytes *from; size_t at; int64_t end; } Give;
static Give g_gives[GIVE_MOST];
static nfds_t g_giving;

static void give_over(nfds_t i) {
    close(g_gives[i].fd);
    board_own_free(g_gives[i].own);
    g_gives[i] = g_gives[--g_giving];
}

// Gives as much as is taken now. 0 when this one is over.
static int give_more(Give *g) {
    while (g->at < g->from->len) {
        ssize_t n = write(g->fd, g->from->data + g->at, g->from->len - g->at);
        if (n > 0) { g->at += (size_t)n; g->end = board_now() + BOARD_WAIT; }
        else if (n < 0 && errno == EAGAIN) return 1;
        else if (n == 0 || errno != EINTR) return 0;
    }
    return 0;
}

static void source_send(void *data, struct wl_proxy *proxy, const char *name, int32_t fd) {
    (void)proxy;
    Own *own = ((Source *)data)->own;
    const Bytes *from = board_own_find(own, name);
    if (!from || g_giving == GIVE_MOST) { close(fd); return; }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    own->shared++;
    g_gives[g_giving++] = (Give){ fd, own, from, 0, board_now() + BOARD_WAIT };
    if (!give_more(&g_gives[g_giving - 1])) give_over(g_giving - 1);
}
static void source_cancelled(void *data, struct wl_proxy *proxy) {
    (void)proxy;
    if (g_source == data) g_source = NULL;
    drop_source(data);
}
static void (*const kSourceTells[])(void) = { (void (*)(void))source_send, (void (*)(void))source_cancelled };

static void registry_add(void *data, struct wl_registry *r, uint32_t id, const char *name, uint32_t version) {
    (void)data; (void)version;
    if (!g_seat && !strcmp(name, "wl_seat")) g_seat = wl_registry_bind(r, id, &wl_seat_interface, 1);
    // The newer protocol wins when a desktop has both.
    else if (!strcmp(name, ext.manager.name)) { g_speaks = &ext; g_manager_id = id; }
    else if (!g_speaks && !strcmp(name, wlr.manager.name)) { g_speaks = &wlr; g_manager_id = id; }
}
static void registry_remove(void *data, struct wl_registry *r, uint32_t id) { (void)data; (void)r; (void)id; }
static const struct wl_registry_listener kRegistry = { registry_add, registry_remove };

static int flush_all(int64_t end) {
    while (wl_display_flush(g_way) < 0) if (errno != EAGAIN || !board_wait(wl_display_get_fd(g_way), POLLOUT, end)) return 0;
    return 1;
}

static void synced(void *data, struct wl_callback *c, uint32_t serial) { (void)c; (void)serial; *(int *)data = 1; }
static const struct wl_callback_listener kSynced = { synced };

// Waits until the desktop has answered everything so far, but never for ever, as wl_display_roundtrip would.
static int settle(void) {
    int done = 0;
    int64_t end = board_now() + BOARD_WAIT;
    struct wl_callback *c = wl_display_sync(g_way);
    if (!c) return 0;
    wl_callback_add_listener(c, &kSynced, &done);
    while (!done) {
        if (wl_display_prepare_read(g_way) != 0) { if (wl_display_dispatch_pending(g_way) < 0) break; continue; }
        if (!flush_all(end) || !board_wait(wl_display_get_fd(g_way), POLLIN, end)) { wl_display_cancel_read(g_way); break; }
        if (wl_display_read_events(g_way) < 0 || wl_display_dispatch_pending(g_way) < 0) break;
    }
    wl_callback_destroy(c);
    return done;
}

static void way_close(void) {
    while (g_giving > 0) give_over(0);
    drop_offer(g_offer);
    drop_source(g_source);
    if (g_device) wl_proxy_marshal_flags(g_device, DEVICE_END, NULL, 1, WL_MARSHAL_FLAG_DESTROY);
    if (g_manager) wl_proxy_marshal_flags(g_manager, MANAGER_END, NULL, 1, WL_MARSHAL_FLAG_DESTROY);
    if (g_seat) wl_seat_destroy(g_seat);
    if (g_registry) wl_registry_destroy(g_registry);
    if (g_way) wl_display_disconnect(g_way);
    g_way = NULL; g_registry = NULL; g_seat = NULL; g_manager = g_device = NULL; g_speaks = NULL;
    g_offer = NULL; g_source = NULL; g_changed = g_on = g_over = 0;
}

// Connects and looks what this desktop offers. 1 when a clipboard program may see the clipboard.
static int meet(void) {
    g_way = wl_display_connect(NULL);
    if (!g_way) return 0;
    g_registry = wl_display_get_registry(g_way);
    if (!g_registry) return 0;
    wl_registry_add_listener(g_registry, &kRegistry, NULL);
    return settle() && g_speaks && g_seat;
}

int board_wayland_can(void) {
    int can = meet();
    way_close();
    return can;
}

static int way_open(void) {
    if (!meet()) { way_close(); return 0; }
    g_manager = wl_registry_bind(g_registry, g_manager_id, &g_speaks->manager, 1);
    if (g_manager) g_device = wl_proxy_marshal_flags(g_manager, MANAGER_DEVICE, &g_speaks->device, 1, 0, NULL, g_seat);
    if (g_device) wl_proxy_add_listener(g_device, (void (**)(void))kDeviceTells, NULL);
    if (!g_device || !settle() || g_over) { way_close(); return 0; }
    return 1;
}

static void way_watch(int on) { g_on = on; g_changed = 0; }

static int way_pump(int extra) {
    while (wl_display_prepare_read(g_way) != 0) if (wl_display_dispatch_pending(g_way) < 0) return 0;
    if (!flush_all(board_now() + BOARD_WAIT)) { wl_display_cancel_read(g_way); return 0; }
    // Handling what was waiting may have found a copy already.
    struct pollfd on[2 + GIVE_MOST] = { { .fd = wl_display_get_fd(g_way), .events = POLLIN }, { .fd = extra, .events = POLLIN } };
    int64_t now = board_now(), left = -1;
    for (nfds_t i = 0; i < g_giving; i++) {
        on[2 + i] = (struct pollfd){ .fd = g_gives[i].fd, .events = POLLOUT };
        int64_t own = g_gives[i].end > now ? g_gives[i].end - now : 0;
        if (left < 0 || own < left) left = own;
    }
    poll(on, 2 + g_giving, g_changed || g_over ? 0 : (int)left);
    if (on[0].revents) { if (wl_display_read_events(g_way) < 0) return 0; }
    else wl_display_cancel_read(g_way);
    // From the last to the first, because the last one takes the place of one that is over. One that stops reading is given up.
    for (nfds_t i = g_giving; i-- > 0;) if (on[2 + i].revents ? !give_more(&g_gives[i]) : board_now() >= g_gives[i].end) give_over(i);
    return wl_display_dispatch_pending(g_way) >= 0 && !g_over;
}

static int way_changed(void) { int was = g_changed; g_changed = 0; return was; }
static int way_newer(void) { return g_changed; }
static uint32_t way_kinds(void) { return g_offer ? g_offer->kinds : 0; }

static int way_read(int as, size_t max, Bytes *out) {
    *out = (Bytes){ 0 };
    if (!g_offer || !HAS(g_offer->kinds, as)) return 0;
    if (HAS(g_offer->kinds, AS_OWN) && g_source) {
        // Asking the desktop would wait for this very thread.
        const Bytes *b = board_own_find(g_source->own, g_offer->names[as]);
        return b && board_add(out, b->data, b->len, max);
    }
    int ends[2], ok = 0;
    if (pipe2(ends, O_CLOEXEC) != 0) return 0;
    fcntl(ends[0], F_SETFL, O_NONBLOCK);
    wl_proxy_marshal_flags(g_offer->proxy, OFFER_RECEIVE, NULL, 1, 0, g_offer->names[as], ends[1]);
    int64_t end = board_now() + BOARD_WAIT;
    int sent = flush_all(end);
    close(ends[1]);
    static uint8_t piece[65536];
    while (sent) {
        ssize_t n = read(ends[0], piece, sizeof piece);
        if (n == 0) { ok = 1; break; }
        if (n > 0) { if (!board_add(out, piece, (size_t)n, max)) break; }
        else if (errno == EINTR) continue;
        else if (errno != EAGAIN || !board_poll(ends[0], POLLIN, end)) break;
    }
    explicit_bzero(piece, sizeof piece);
    close(ends[0]);
    if (!ok) board_wipe(out);
    return ok;
}

static int way_put(Own *own) {
    Source *s = calloc(1, sizeof *s);
    if (s) s->proxy = wl_proxy_marshal_flags(g_manager, MANAGER_SOURCE, &g_speaks->source, 1, 0, NULL);
    if (!s || !s->proxy) { free(s); board_own_free(own); return 0; }
    s->own = own;
    wl_proxy_add_listener(s->proxy, (void (**)(void))kSourceTells, s);
    for (size_t i = 0; i < own->count; i++) wl_proxy_marshal_flags(s->proxy, SOURCE_OFFER, NULL, 1, 0, own->names[i].name);
    // The one before is told that it is over, and is freed then.
    g_source = s;
    wl_proxy_marshal_flags(g_device, DEVICE_SELECT, NULL, 1, 0, s->proxy);
    return settle() && g_source == s;
}

// Wayland does not say which app is in front, or who copied.
static const char *way_front(void) { return ""; }

const Board board_wayland = { way_open, way_close, way_watch, way_pump, way_changed, way_newer, way_kinds, way_read, way_put, way_front, way_front };
