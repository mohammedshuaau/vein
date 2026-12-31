// A blur behind the launcher, where the desktop makes one: KWin under X11, which reads from a property of a window what to blur. It says that it does so
// with the same property on the root window, and takes that away when the effect is switched off.
// Under Wayland the wish has to come over the connection that owns the window (ext-background-effect, org_kde_kwin_blur). That one belongs to Blood, which
// hands out neither it nor the window, so there the panel keeps the solid colour of the skin.
#include "vein_linux.h"
#include <stdlib.h>
#include <unistd.h>
#include <xcb/xcb.h>

enum { RADIUS_MAX = 128, WINDOWS_MAX = 4000 };

// It stays open: the panel changes its height while somebody types.
static xcb_connection_t *g_x;
static xcb_window_t g_root, g_panel;
static xcb_atom_t g_blur, g_pid;

static xcb_atom_t atom(const char *name) {
    xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(g_x, xcb_intern_atom(g_x, 0, (uint16_t)strlen(name), name), NULL);
    xcb_atom_t a = r ? r->atom : XCB_ATOM_NONE;
    free(r);
    return a;
}

static int open_x(void) {
    if (g_x && !xcb_connection_has_error(g_x)) {
        // Every program is told when the keyboard changes, and nobody else reads that here.
        xcb_generic_event_t *news;
        while ((news = xcb_poll_for_event(g_x))) free(news);
        return 1;
    }
    if (g_x) xcb_disconnect(g_x);
    g_panel = 0;
    int number = 0;
    g_x = xcb_connect(NULL, &number);
    if (!xcb_connection_has_error(g_x)) {
        xcb_screen_iterator_t screen = xcb_setup_roots_iterator(xcb_get_setup(g_x));
        while (number-- > 0 && screen.rem) xcb_screen_next(&screen);
        g_root = screen.rem ? screen.data->root : 0;
        g_blur = atom("_KDE_NET_WM_BLUR_BEHIND_REGION");
        g_pid = atom("_NET_WM_PID");
        if (g_root && g_blur && g_pid) return 1;
    }
    xcb_disconnect(g_x);
    g_x = NULL;
    return 0;
}

static xcb_get_property_reply_t *property(xcb_window_t window, xcb_atom_t name, uint32_t words) {
    return xcb_get_property_reply(g_x, xcb_get_property(g_x, 0, window, name, XCB_ATOM_ANY, 0, words), NULL);
}

static int is_blurring(void) {
    xcb_get_property_reply_t *r = property(g_root, g_blur, 0);
    int there = r && r->type != XCB_ATOM_NONE;
    free(r);
    return there;
}

// Whether it is Vein's own panel. Its other windows are called something more.
static int is_panel(xcb_window_t window) {
    xcb_get_property_reply_t *pid = property(window, g_pid, 1), *name = property(window, XCB_ATOM_WM_NAME, 4);
    int own = pid && pid->format == 32 && xcb_get_property_value_length(pid) == 4 && *(uint32_t *)xcb_get_property_value(pid) == (uint32_t)getpid();
    own = own && name && name->format == 8 && xcb_get_property_value_length(name) == 4 && memcmp(xcb_get_property_value(name), "Vein", 4) == 0;
    free(pid);
    free(name);
    return own;
}

// A window manager puts windows into frames of its own, so it is looked for some steps below the root.
static xcb_window_t find_panel(xcb_window_t from, int depth, int *left) {
    xcb_query_tree_reply_t *tree = xcb_query_tree_reply(g_x, xcb_query_tree(g_x, from), NULL);
    xcb_window_t found = 0;
    int count = tree ? xcb_query_tree_children_length(tree) : 0;
    for (int i = count - 1; i >= 0 && !found && (*left)-- > 0; i--) {
        xcb_window_t one = xcb_query_tree_children(tree)[i];
        found = is_panel(one) ? one : depth > 0 ? find_panel(one, depth - 1, left) : 0;
    }
    free(tree);
    return found;
}

// A rectangle with round corners as a list of plain ones: x, y, width, height.
static uint32_t shape(uint32_t w, uint32_t h, uint32_t radius, uint32_t *out) {
    uint32_t n = 0, before = UINT32_MAX;
    for (uint32_t y = 0; y < h; y++) {
        uint32_t edge = y < radius ? y : h - 1 - y < radius ? h - 1 - y : radius;
        // How far the row begins inside, measured from the middle of it, in halves so that whole numbers do.
        uint32_t in = 0, up = edge < radius ? 2 * (radius - edge) - 1 : 0;
        while (up && 4 * (radius - in) * (radius - in) + up * up > 4 * radius * radius) in++;
        if (in == before) { out[n - 1]++; continue; }
        before = in;
        out[n++] = in; out[n++] = y; out[n++] = w - 2 * in; out[n++] = 1;
    }
    return n;
}

// kind 0 none, everything else a blur. 1 only while the desktop really makes one.
uint32_t vein_glass(uint32_t kind, uint32_t dark, float height, float radius, uint32_t animate) {
    (void)dark; (void)animate;
    const char *wayland = getenv("WAYLAND_DISPLAY"), *x = getenv("DISPLAY");
    if ((wayland && wayland[0]) || !x || !x[0] || (kind == 0 && !g_panel) || !open_x()) return 0;
    if (!g_panel || !is_panel(g_panel)) {
        int left = WINDOWS_MAX;
        g_panel = find_panel(g_root, 2, &left);
    }
    if (!g_panel) return 0;
    xcb_get_geometry_reply_t *now = xcb_get_geometry_reply(g_x, xcb_get_geometry(g_x, g_panel), NULL);
    // Without a channel for how solid it is nothing behind the window can be seen.
    int clear = now && now->depth == 32 && now->width > 0 && now->height > 0;
    uint32_t w = clear ? now->width : 0, h = clear ? now->height : 0;
    free(now);
    if (kind == 0 || !clear || !(height >= 1) || !is_blurring()) {
        xcb_delete_property(g_x, g_panel, g_blur);
        xcb_flush(g_x);
        return 0;
    }
    // Blood draws one point as one dot under X11.
    if (height < (float)h) h = (uint32_t)height;
    uint32_t most = (w < h ? w : h) / 2, round = radius > 0 ? (uint32_t)(radius < RADIUS_MAX ? radius : RADIUS_MAX) : 0;
    uint32_t list[(2 * RADIUS_MAX + 1) * 4];
    uint32_t n = shape(w, h, round < most ? round : most, list);
    xcb_generic_error_t *no = xcb_request_check(g_x, xcb_change_property_checked(g_x, XCB_PROP_MODE_REPLACE, g_panel, g_blur, XCB_ATOM_CARDINAL, 32, n, list));
    int done = !no && !xcb_connection_has_error(g_x);
    free(no);
    return (uint32_t)done;
}
