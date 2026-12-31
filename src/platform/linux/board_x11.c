// The clipboard of X11, and of Wayland desktops that only share theirs through Xwayland (GNOME). The XFixes extension tells about copies.
#include "board.h"
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/uio.h>
#include <xcb/xcb.h>
#include <xcb/xcbext.h>

enum { TARGETS, TIMESTAMP, INCR, CLIPBOARD, STAMP, ACTIVE, SLOTS, ATOM_COUNT = SLOTS + 8 };
static const char *const kNames[ATOM_COUNT] = { "TARGETS", "TIMESTAMP", "INCR", "CLIPBOARD", "VEIN_STAMP", "_NET_ACTIVE_WINDOW",
    "VEIN_SLOT_0", "VEIN_SLOT_1", "VEIN_SLOT_2", "VEIN_SLOT_3", "VEIN_SLOT_4", "VEIN_SLOT_5", "VEIN_SLOT_6", "VEIN_SLOT_7" };
enum { PIECE = 256 * 1024, TARGETS_MAX = 256, LEFT_MS = 750 };

static xcb_connection_t *g_x;
static xcb_window_t g_win, g_root;
static xcb_atom_t g_atoms[ATOM_COUNT], g_as[AS_COUNT];
static xcb_timestamp_t g_since;
static xcb_extension_t g_fixes = { "XFIXES", 0 };
static uint8_t g_told;
static int g_changed;
// Counts copies of others. A question about one that is over needs no more waiting.
static unsigned g_copies, g_asked;
static Own *g_own;
static xcb_atom_t g_own_atoms[OWN_NAMES];
// Each question has the next slot, so that a late answer to an older one is not taken for the new one.
static xcb_atom_t g_slot;
static unsigned g_turn;
// The app in front now and the one before, and both as they were at the last copy.
static char g_front[256], g_left[256], g_copied_in[256], g_copied_after[256];
static int64_t g_left_at;
// While Vein puts something there itself, nothing interrupts it.
static int g_patient;

static xcb_atom_t atom(const char *name) {
    xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(g_x, xcb_intern_atom(g_x, 0, (uint16_t)strlen(name), name), NULL);
    xcb_atom_t a = r ? r->atom : XCB_ATOM_NONE;
    free(r);
    return a;
}

// XFixes has a library of its own, but only two of its requests are needed. libxcb fills in the first four bytes.
static unsigned fixes_send(uint8_t request, void *body, size_t size, int silent) {
    struct iovec parts[4] = { { 0 } };
    parts[2].iov_base = body;
    parts[2].iov_len = size;
    xcb_protocol_request_t what = { .count = 1, .ext = &g_fixes, .opcode = request, .isvoid = (uint8_t)silent };
    return xcb_send_request(g_x, 0, parts + 2, &what);
}

static int fixes_open(void) {
    const xcb_query_extension_reply_t *ext = xcb_get_extension_data(g_x, &g_fixes);
    if (!ext || !ext->present) return 0;
    g_told = ext->first_event;
    struct { uint8_t major, minor; uint16_t length; uint32_t v, w; } ask = { .v = 5 };
    void *answer = xcb_wait_for_reply(g_x, fixes_send(0, &ask, sizeof ask, 0), NULL);
    free(answer);
    return answer != NULL;
}

// The class of the window in front, which is what X11 has for the name of an app.
static void read_front(void) {
    g_front[0] = 0;
    xcb_get_property_reply_t *r = xcb_get_property_reply(g_x, xcb_get_property(g_x, 0, g_root, g_atoms[ACTIVE], XCB_ATOM_WINDOW, 0, 1), NULL);
    xcb_window_t w = r && r->format == 32 && xcb_get_property_value_length(r) == 4 ? *(xcb_window_t *)xcb_get_property_value(r) : 0;
    free(r);
    if (!w) return;
    r = xcb_get_property_reply(g_x, xcb_get_property(g_x, 0, w, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 0, 128), NULL);
    if (!r) return;
    const char *text = xcb_get_property_value(r);
    size_t n = (size_t)xcb_get_property_value_length(r), first = strnlen(text, n);
    // Two names, each with a zero at its end. The second is the app.
    if (first + 1 < n) {
        size_t size = strnlen(text + first + 1, n - first - 1);
        if (size >= sizeof g_front) size = sizeof g_front - 1;
        memcpy(g_front, text + first + 1, size);
        g_front[size] = 0;
    }
    free(r);
}

static void look_front(void) {
    char before[sizeof g_front];
    memcpy(before, g_front, sizeof before);
    read_front();
    // A window manager may say the same thing twice.
    if (before[0] && strcmp(before, g_front) != 0) { memcpy(g_left, before, sizeof g_left); g_left_at = board_now(); }
}

static void serve(const xcb_selection_request_event_t *q) {
    xcb_atom_t to = q->property ? q->property : q->target;
    int ok = 0;
    if (g_own && q->selection == g_atoms[CLIPBOARD]) {
        if (q->target == g_atoms[TARGETS]) {
            xcb_atom_t list[OWN_NAMES + 2] = { g_atoms[TARGETS], g_atoms[TIMESTAMP] };
            uint32_t n = 2;
            for (size_t i = 0; i < g_own->count; i++) list[n++] = g_own_atoms[i];
            xcb_change_property(g_x, XCB_PROP_MODE_REPLACE, q->requestor, to, XCB_ATOM_ATOM, 32, n, list);
            ok = 1;
        } else if (q->target == g_atoms[TIMESTAMP]) {
            xcb_change_property(g_x, XCB_PROP_MODE_REPLACE, q->requestor, to, XCB_ATOM_INTEGER, 32, 1, &g_since);
            ok = 1;
        } else for (size_t i = 0; i < g_own->count && !ok; i++) {
            if (g_own_atoms[i] != q->target) continue;
            const Bytes *b = &g_own->blobs[g_own->names[i].blob];
            // One request has a largest size, so a large picture goes over in pieces before the other side is told.
            size_t at = 0;
            do {
                size_t n = b->len - at < PIECE ? b->len - at : PIECE;
                xcb_change_property(g_x, at ? XCB_PROP_MODE_APPEND : XCB_PROP_MODE_REPLACE, q->requestor, to, q->target, 8, (uint32_t)n, b->data + at);
                at += n;
            } while (at < b->len);
            ok = 1;
        }
    }
    union { xcb_selection_notify_event_t e; char room[32]; } a = { 0 };
    a.e.response_type = XCB_SELECTION_NOTIFY;
    a.e.time = q->time;
    a.e.requestor = q->requestor;
    a.e.selection = q->selection;
    a.e.target = q->target;
    a.e.property = ok ? to : XCB_ATOM_NONE;
    xcb_send_event(g_x, 0, q->requestor, XCB_EVENT_MASK_NO_EVENT, a.room);
}

static void handle(const xcb_generic_event_t *e) {
    uint8_t type = e->response_type & 0x7f;
    if (type == XCB_SELECTION_REQUEST) serve((const void *)e);
    else if (type == XCB_SELECTION_CLEAR) {
        const xcb_selection_clear_event_t *gone = (const void *)e;
        // An old goodbye can arrive after Vein took the clipboard again.
        if (gone->selection == g_atoms[CLIPBOARD] && (int32_t)(gone->time - g_since) >= 0) { board_own_free(g_own); g_own = NULL; }
    } else if (type == XCB_PROPERTY_NOTIFY) {
        const xcb_property_notify_event_t *p = (const void *)e;
        if (p->window == g_root && p->atom == g_atoms[ACTIVE]) look_front();
    } else if (g_told && type == g_told) {
        const struct { uint8_t type, how; uint16_t seq; uint32_t window, owner, selection; } *t = (const void *)e;
        if (t->selection == g_atoms[CLIPBOARD] && t->owner != g_win && t->owner) {
            g_changed = 1;
            g_copies++;
            memcpy(g_copied_in, g_front, sizeof g_copied_in);
            if (board_now() - g_left_at <= LEFT_MS) memcpy(g_copied_after, g_left, sizeof g_copied_after);
            else g_copied_after[0] = 0;
        }
    }
}

// The next event of this kind for Vein's own window. Everything else that comes meanwhile is handled.
static xcb_generic_event_t *await(uint8_t type, xcb_atom_t about, int64_t end) {
    xcb_flush(g_x);
    for (;;) {
        xcb_generic_event_t *e;
        while ((e = xcb_poll_for_event(g_x))) {
            uint8_t is = e->response_type & 0x7f;
            const xcb_property_notify_event_t *p = (const void *)e;
            const xcb_selection_notify_event_t *s = (const void *)e;
            if (is == type && type == XCB_PROPERTY_NOTIFY && p->window == g_win && p->atom == about && p->state == XCB_PROPERTY_NEW_VALUE) return e;
            if (is == type && type == XCB_SELECTION_NOTIFY && s->requestor == g_win && s->target == about && (s->property == g_slot || !s->property)) return e;
            handle(e);
            free(e);
        }
        xcb_flush(g_x);
        int fd = xcb_get_file_descriptor(g_x);
        if (!g_patient && g_copies != g_asked) return NULL;
        if (xcb_connection_has_error(g_x) || !(g_patient ? board_wait : board_poll)(fd, POLLIN, end)) return NULL;
    }
}

// Asks the owner for the clipboard as `target`, and leaves the first answer in the slot.
static xcb_get_property_reply_t *ask(xcb_atom_t target, size_t max, int64_t end) {
    g_asked = g_copies;
    g_slot = g_atoms[SLOTS + g_turn++ % (ATOM_COUNT - SLOTS)];
    xcb_delete_property(g_x, g_win, g_slot);
    xcb_convert_selection(g_x, g_win, g_atoms[CLIPBOARD], target, g_slot, XCB_CURRENT_TIME);
    xcb_selection_notify_event_t *told = (void *)await(XCB_SELECTION_NOTIFY, target, end);
    int ok = told && told->property == g_slot;
    free(told);
    if (!ok) return NULL;
    return xcb_get_property_reply(g_x, xcb_get_property(g_x, 0, g_win, g_slot, XCB_GET_PROPERTY_TYPE_ANY, 0, (uint32_t)(max / 4 + 1)), NULL);
}

// A reply can hold what was copied, and that can be a secret.
static void drop_reply(xcb_get_property_reply_t *r) {
    if (r) explicit_bzero(xcb_get_property_value(r), (size_t)xcb_get_property_value_length(r));
    free(r);
}

static int take_value(xcb_get_property_reply_t *r, size_t max, Bytes *out) {
    return r && r->format == 8 && r->bytes_after == 0 && board_add(out, xcb_get_property_value(r), (size_t)xcb_get_property_value_length(r), max);
}

static int read_once(int as, size_t max, Bytes *out) {
    *out = (Bytes){ 0 };
    int64_t last = board_now() + BOARD_WAIT, end = board_now() + BOARD_WAIT / 2;
    xcb_get_property_reply_t *r = ask(g_as[as], max, end);
    int ok = 0;
    if (r && r->type == g_atoms[INCR]) {
        // It comes in pieces: each time the slot is emptied, the owner fills it again. An empty piece is the end.
        for (;;) {
            drop_reply(r);
            r = NULL;
            xcb_delete_property(g_x, g_win, g_slot);
            xcb_generic_event_t *more = await(XCB_PROPERTY_NOTIFY, g_slot, end);
            if (!more) break;
            free(more);
            r = xcb_get_property_reply(g_x, xcb_get_property(g_x, 0, g_win, g_slot, XCB_GET_PROPERTY_TYPE_ANY, 0, (uint32_t)(max / 4 + 1)), NULL);
            // Gone again before it was read: the next piece is still to come.
            if (r && r->type == XCB_ATOM_NONE) continue;
            if (r && xcb_get_property_value_length(r) == 0 && r->bytes_after == 0) { ok = 1; break; }
            if (!take_value(r, max, out)) break;
            // As long as something comes, it may take the whole time.
            end = board_now() + BOARD_WAIT / 2 < last ? board_now() + BOARD_WAIT / 2 : last;
        }
    } else ok = take_value(r, max, out);
    drop_reply(r);
    xcb_delete_property(g_x, g_win, g_slot);
    xcb_flush(g_x);
    if (!ok) board_wipe(out);
    return ok;
}

// Some programs forget one of two that read at the same time, and GNOME reads every copy as well. A second question helps.
static int x_read(int as, size_t max, Bytes *out) {
    int64_t end = board_now() + BOARD_WAIT / 2;
    return g_as[as] && (read_once(as, max, out) || (board_now() >= end && read_once(as, max, out)));
}

static uint32_t x_kinds(void) {
    memset(g_as, 0, sizeof g_as);
    xcb_get_property_reply_t *r = ask(g_atoms[TARGETS], TARGETS_MAX * 4, board_now() + BOARD_WAIT);
    uint32_t kinds = 0;
    if (r && r->format == 32) {
        const xcb_atom_t *list = xcb_get_property_value(r);
        size_t n = (size_t)xcb_get_property_value_length(r) / 4;
        if (n > TARGETS_MAX) n = TARGETS_MAX;
        xcb_get_atom_name_cookie_t asked[TARGETS_MAX];
        for (size_t i = 0; i < n; i++) asked[i] = xcb_get_atom_name(g_x, list[i]);
        for (size_t i = 0; i < n; i++) {
            xcb_get_atom_name_reply_t *name = xcb_get_atom_name_reply(g_x, asked[i], NULL);
            int as = name ? board_kind(xcb_get_atom_name_name(name), (size_t)xcb_get_atom_name_name_length(name)) : AS_COUNT;
            free(name);
            if (as < AS_COUNT && !g_as[as]) { g_as[as] = list[i]; kinds |= 1u << as; }
        }
    }
    free(r);
    return kinds;
}

static void x_close(void) {
    board_own_free(g_own);
    g_own = NULL;
    if (g_x) xcb_disconnect(g_x);
    g_x = NULL;
    g_changed = 0;
    g_front[0] = g_left[0] = g_copied_in[0] = g_copied_after[0] = 0;
}

static int x_open(void) {
    int which = 0;
    g_x = xcb_connect(NULL, &which);
    if (xcb_connection_has_error(g_x)) { x_close(); return 0; }
    xcb_screen_iterator_t it = xcb_setup_roots_iterator(xcb_get_setup(g_x));
    while (which-- > 0 && it.rem > 1) xcb_screen_next(&it);
    g_root = it.data->root;
    g_win = xcb_generate_id(g_x);
    uint32_t mask = XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_create_window(g_x, XCB_COPY_FROM_PARENT, g_win, g_root, 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT, XCB_CW_EVENT_MASK, &mask);
    for (int i = 0; i < ATOM_COUNT; i++) g_atoms[i] = atom(kNames[i]);
    if (!fixes_open() || xcb_connection_has_error(g_x)) { x_close(); return 0; }
    return 1;
}

static void x_watch(int on) {
    struct { uint8_t major, minor; uint16_t length; uint32_t window, selection, mask; } ask_told = { .window = g_win, .selection = g_atoms[CLIPBOARD], .mask = on ? 1 : 0 };
    fixes_send(2, &ask_told, sizeof ask_told, 1);
    uint32_t mask = on ? XCB_EVENT_MASK_PROPERTY_CHANGE : XCB_EVENT_MASK_NO_EVENT;
    xcb_change_window_attributes(g_x, g_root, XCB_CW_EVENT_MASK, &mask);
    if (on) look_front();
    g_changed = 0;
    xcb_flush(g_x);
}

static int x_pump(int extra) {
    xcb_generic_event_t *e = xcb_poll_for_event(g_x);
    if (!e) {
        xcb_flush(g_x);
        struct pollfd on[2] = { { .fd = xcb_get_file_descriptor(g_x), .events = POLLIN }, { .fd = extra, .events = POLLIN } };
        poll(on, 2, -1);
        e = xcb_poll_for_event(g_x);
    }
    for (; e; e = xcb_poll_for_event(g_x)) { handle(e); free(e); }
    xcb_flush(g_x);
    return !xcb_connection_has_error(g_x);
}

static int x_changed(void) { int was = g_changed; g_changed = 0; return was; }

static int x_newer(void) { return g_changed; }

static int x_put(Own *own) {
    // The rules of X11 want the time of an event, which writing nothing to a property of one's own gives.
    xcb_change_property(g_x, XCB_PROP_MODE_APPEND, g_win, g_atoms[STAMP], XCB_ATOM_INTEGER, 32, 0, NULL);
    xcb_property_notify_event_t *stamp = NULL;
    g_patient = 1;
    stamp = (void *)await(XCB_PROPERTY_NOTIFY, g_atoms[STAMP], board_now() + BOARD_WAIT);
    g_patient = 0;
    if (!stamp) { board_own_free(own); return 0; }
    g_since = stamp->time;
    free(stamp);
    board_own_free(g_own);
    g_own = own;
    for (size_t i = 0; i < own->count; i++) g_own_atoms[i] = atom(own->names[i].name);
    xcb_set_selection_owner(g_x, g_win, g_atoms[CLIPBOARD], g_since);
    xcb_get_selection_owner_reply_t *r = xcb_get_selection_owner_reply(g_x, xcb_get_selection_owner(g_x, g_atoms[CLIPBOARD]), NULL);
    int mine = r && r->owner == g_win;
    free(r);
    if (!mine) { board_own_free(g_own); g_own = NULL; }
    return mine;
}

static const char *x_front(void) { return g_copied_in; }
static const char *x_left(void) { return g_copied_after; }

const Board board_x11 = { x_open, x_close, x_watch, x_pump, x_changed, x_newer, x_kinds, x_read, x_put, x_front, x_left };
