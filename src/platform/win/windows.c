// Window management, window switcher (`WIN-15`), menu search (`WIN-16`), and frontmost app (`SNIP-09`) on Windows.
#include "vein_win.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    WIN_LEFT = 1, WIN_RIGHT = 2, WIN_TOP = 3, WIN_BOTTOM = 4,
    WIN_FIRST_THIRD = 5, WIN_CENTER_THIRD = 6, WIN_LAST_THIRD = 7,
    WIN_FIRST_TWO_THIRDS = 8, WIN_LAST_TWO_THIRDS = 9,
    WIN_TOP_LEFT = 10, WIN_TOP_RIGHT = 11, WIN_BOTTOM_LEFT = 12, WIN_BOTTOM_RIGHT = 13,
    WIN_MAXIMIZE = 14, WIN_CENTER = 15, WIN_RESTORE = 16,
    WIN_NEXT_DISPLAY = 17, WIN_GROW = 18, WIN_SHRINK = 19
};

// The window that was moved last, where it was, and whether it filled the display.
static HWND g_prev_hwnd;
static RECT g_prev_rect;
static int g_prev_full;

static void remember(HWND window) { g_prev_hwnd = window; g_prev_full = IsZoomed(window); GetWindowRect(window, &g_prev_rect); }

// Asked for, not waited for: a program that hangs must not hold Vein.
static int32_t move_to(HWND window, int x, int y, int w, int h) {
    UINT how = SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS;
    RECT to = { x, y, x + w, y + h };
    int other = MonitorFromRect(&to, MONITOR_DEFAULTTONEAREST) != MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    ShowWindowAsync(window, SW_RESTORE);
    if (!SetWindowPos(window, NULL, x, y, w, h, how)) return 0;
    // On a display with another scaling a program first makes itself larger or smaller. Then it gets its size once more.
    if (other) SetWindowPos(window, NULL, x, y, w, h, how);
    return 1;
}

// Full size on the display where `room` is. Windows fills the one on which the window stands, so it goes there first.
static int32_t fill(HWND window, const RECT *room) {
    MONITORINFO on = { .cbSize = sizeof on };
    if (!GetMonitorInfoW(MonitorFromRect(room, MONITOR_DEFAULTTONEAREST), &on)) return 0;
    RECT all = on.rcWork;
    int w = (all.right - all.left) / 2, h = (all.bottom - all.top) / 2;
    if (!move_to(window, all.left + w / 2, all.top + h / 2, w, h)) return 0;
    return ShowWindowAsync(window, SW_MAXIMIZE) || IsWindow(window);
}

static void apply_gap_rect(int *x, int *y, int *w, int *h, int gap) {
    if (gap <= 0 || *w <= gap * 2 + 40 || *h <= gap * 2 + 40) return;
    *x += gap; *y += gap; *w -= gap * 2; *h -= gap * 2;
}

typedef struct { HMONITOR all[16]; int count; } Displays;

static BOOL CALLBACK add_display(HMONITOR one, HDC dc, LPRECT at, LPARAM given) {
    Displays *d = (Displays *)given;
    (void)dc; (void)at;
    if (d->count < 16) d->all[d->count++] = one;
    return TRUE;
}

// The room of the display after this one. 0 when there is only one.
static int next_display(HMONITOR now, RECT *room) {
    Displays d = { 0 };
    EnumDisplayMonitors(NULL, NULL, add_display, (LPARAM)&d);
    if (d.count < 2) return 0;
    int at = 0;
    for (int i = 0; i < d.count; i++) if (d.all[i] == now) at = (i + 1) % d.count;
    MONITORINFO about = { .cbSize = sizeof about };
    if (!GetMonitorInfoW(d.all[at], &about)) return 0;
    *room = about.rcWork;
    return 1;
}

int32_t vein_window_place(uint32_t packed) {
    uint32_t action = packed & 0xFFFFu;
    int gap = (int)((packed >> 16) & 0xFFu);
    if (gap > 48) gap = 48;
    HWND hw = vein_target();
    if (!hw) return 0;
    RECT cur;
    if (!GetWindowRect(hw, &cur)) return 0;
    HMONITOR mon = MonitorFromWindow(hw, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi; mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return 0;
    RECT wa = mi.rcWork;
    int sw = wa.right - wa.left, sh = wa.bottom - wa.top;
    int cw = cur.right - cur.left, ch = cur.bottom - cur.top;
    int x = cur.left, y = cur.top, w = cw, h = ch;
    int do_gap = 1;
    if (action == WIN_RESTORE) {
        if (g_prev_hwnd != hw) return -2;
        if (g_prev_full) return fill(hw, &g_prev_rect);
        x = g_prev_rect.left; y = g_prev_rect.top;
        w = g_prev_rect.right - g_prev_rect.left; h = g_prev_rect.bottom - g_prev_rect.top;
    } else {
        int hw2 = sw / 2, hh2 = sh / 2, tw = sw / 3;
        switch (action) {
            case WIN_LEFT: x = wa.left; y = wa.top; w = hw2; h = sh; break;
            case WIN_RIGHT: x = wa.left + hw2; y = wa.top; w = sw - hw2; h = sh; break;
            case WIN_TOP: x = wa.left; y = wa.top; w = sw; h = hh2; break;
            case WIN_BOTTOM: x = wa.left; y = wa.top + hh2; w = sw; h = sh - hh2; break;
            case WIN_FIRST_THIRD: x = wa.left; y = wa.top; w = tw; h = sh; break;
            case WIN_CENTER_THIRD: x = wa.left + tw; y = wa.top; w = tw; h = sh; break;
            case WIN_LAST_THIRD: x = wa.left + tw * 2; y = wa.top; w = sw - tw * 2; h = sh; break;
            case WIN_FIRST_TWO_THIRDS: x = wa.left; y = wa.top; w = tw * 2; h = sh; break;
            case WIN_LAST_TWO_THIRDS: x = wa.left + tw; y = wa.top; w = sw - tw; h = sh; break;
            case WIN_TOP_LEFT: x = wa.left; y = wa.top; w = hw2; h = hh2; break;
            case WIN_TOP_RIGHT: x = wa.left + hw2; y = wa.top; w = sw - hw2; h = hh2; break;
            case WIN_BOTTOM_LEFT: x = wa.left; y = wa.top + hh2; w = hw2; h = sh - hh2; break;
            case WIN_BOTTOM_RIGHT: x = wa.left + hw2; y = wa.top + hh2; w = sw - hw2; h = sh - hh2; break;
            case WIN_MAXIMIZE: x = wa.left; y = wa.top; w = sw; h = sh; break;
            case WIN_CENTER:
                do_gap = 0;
                // Larger than the display, its title would be out of reach.
                if (w > sw) w = sw;
                if (h > sh) h = sh;
                x = wa.left + (sw - w) / 2; y = wa.top + (sh - h) / 2;
                break;
            case WIN_GROW:
            case WIN_SHRINK: {
                do_gap = 0;
                double sc = action == WIN_GROW ? 1.1 : 0.9;
                int nw = (int)(cw * sc), nh = (int)(ch * sc);
                if (nw < 320) nw = 320; if (nw > sw) nw = sw;
                if (nh < 240) nh = 240; if (nh > sh) nh = sh;
                x = cur.left + (cw - nw) / 2; y = cur.top + (ch - nh) / 2;
                if (x < wa.left) x = wa.left; if (x + nw > wa.right) x = wa.right - nw;
                if (y < wa.top) y = wa.top; if (y + nh > wa.bottom) y = wa.bottom - nh;
                w = nw; h = nh;
                break;
            }
            case WIN_NEXT_DISPLAY: {
                do_gap = 0;
                RECT next;
                if (!next_display(mon, &next)) return -3;
                if (IsZoomed(hw)) { remember(hw); return fill(hw, &next); }
                // At the same place and of the same share of the display, however large that is.
                int nw = next.right - next.left, nh = next.bottom - next.top;
                x = next.left + MulDiv(cur.left - wa.left, nw, sw); y = next.top + MulDiv(cur.top - wa.top, nh, sh);
                w = MulDiv(cw, nw, sw); h = MulDiv(ch, nh, sh);
                break;
            }
            default: return 0;
        }
        if (do_gap) { apply_gap_rect(&x, &y, &w, &h, gap); vein_add_unseen_border(hw, &x, &y, &w, &h); }
        remember(hw);
    }
    return move_to(hw, x, y, w, h);
}

int32_t vein_window_place_rect(uint32_t x_bp, uint32_t y_bp, uint32_t w_bp, uint32_t h_bp, uint32_t gap_px) {
    if (w_bp == 0 || h_bp == 0 || x_bp > 10000 || y_bp > 10000 || w_bp > 10000 || h_bp > 10000) return 0;
    HWND hw = vein_target();
    if (!hw) return 0;
    HMONITOR mon = MonitorFromWindow(hw, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi; mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return 0;
    RECT wa = mi.rcWork;
    int sw = wa.right - wa.left, sh = wa.bottom - wa.top;
    int x = wa.left + (int)((sw * (long long)x_bp) / 10000);
    int y = wa.top + (int)((sh * (long long)y_bp) / 10000);
    int w = (int)((sw * (long long)w_bp) / 10000);
    int h = (int)((sh * (long long)h_bp) / 10000);
    apply_gap_rect(&x, &y, &w, &h, (int)(gap_px > 48 ? 48 : gap_px));
    vein_add_unseen_border(hw, &x, &y, &w, &h);
    remember(hw);
    return move_to(hw, x, y, w, h);
}

// As many lines of menus as on the other systems (src/windows/layouts.blood).
enum { MENU_ITEMS_MAX = 400, LIST_ROOM = 131072 };

typedef struct { char *buf; size_t len; int count; } WinListCtx;

static void append_str(WinListCtx *c, const char *s) {
    size_t n = strlen(s);
    if (!c->buf || c->len + n + 1 >= LIST_ROOM) return;
    memcpy(c->buf + c->len, s, n);
    c->len += n;
    c->buf[c->len] = '\0';
}

static uint64_t hand_over(WinListCtx *c, uint8_t *out, uint64_t cap) {
    if (out && cap > 0 && c->len > 0) memcpy(out, c->buf, c->len < cap ? c->len : (size_t)cap);
    free(c->buf);
    return (uint64_t)c->len;
}

static BOOL CALLBACK enum_win_cb(HWND hw, LPARAM lp) {
    WinListCtx *ctx = (WinListCtx *)lp;
    if (ctx->count >= 64 || !vein_is_plain(hw)) return TRUE;
    char title[TITLE_ROOM], app[800], line[TITLE_ROOM + 840];
    if (!vein_title(hw, title)) return TRUE;
    // What its maker calls it, or the name of its file.
    if (!vein_owner_label(hw, app, sizeof app) && !vein_owner_name(hw, app, sizeof app)) lstrcpyA(app, "Window");
    for (char *p = app; *p; p++) if (*p == '\t' || *p == '\n' || *p == '\r') *p = ' ';
    snprintf(line, sizeof(line), "%llu\t%s\t%s\n", (unsigned long long)(uintptr_t)hw, app, title);
    append_str(ctx, line);
    ctx->count++;
    return TRUE;
}

uint64_t vein_list_windows(uint8_t *out, uint64_t cap) {
    WinListCtx ctx = { .buf = malloc(LIST_ROOM) };
    EnumWindows(enum_win_cb, (LPARAM)&ctx);
    return hand_over(&ctx, out, cap);
}

int32_t vein_focus_window(const uint8_t *wid, uint64_t len) {
    if (!wid || len == 0 || len > 32) return 0;
    char s[40]; memcpy(s, wid, (size_t)len); s[len] = '\0';
    HWND hw = (HWND)(uintptr_t)strtoull(s, NULL, 10);
    if (!hw || !IsWindow(hw)) return 0;
    if (IsIconic(hw)) ShowWindowAsync(hw, SW_RESTORE);
    return SetForegroundWindow(hw) ? 1 : 0;
}

// The words of one line of a menu, without the sign for its key. Room for 128 letters in UTF-8.
enum { LINE_ROOM = 128 * 3 + 1, PATH_ROOM = 1200 };

static int menu_words(HMENU menu, int at, char *out) {
    wchar_t wide[128];
    char name[LINE_ROOM];
    if (GetMenuStringW(menu, (UINT)at, wide, 128, MF_BYPOSITION) <= 0 || !vein_to_utf8(wide, name, sizeof name)) return 0;
    size_t j = 0;
    for (const char *p = name; *p; p++) if (*p != '&') out[j++] = *p == '\t' || *p == '\n' || *p == '\r' ? ' ' : *p;
    out[j] = 0;
    return j > 0;
}

// Whether the program takes this line now. It shows the others grey.
static int is_on(HMENU menu, int at) { UINT state = GetMenuState(menu, (UINT)at, MF_BYPOSITION); return state != (UINT)-1 && !(state & (MF_GRAYED | MF_DISABLED)); }

static void walk_menu(HMENU menu, const char *prefix, int depth, WinListCtx *ctx) {
    if (!menu || depth > 2 || ctx->count >= MENU_ITEMS_MAX) return;
    int cnt = GetMenuItemCount(menu);
    for (int i = 0; i < cnt && ctx->count < MENU_ITEMS_MAX; i++) {
        char clean[LINE_ROOM], path[PATH_ROOM];
        if (!menu_words(menu, i, clean)) continue;
        if (prefix[0]) snprintf(path, sizeof(path), "%s > %s", prefix, clean);
        else snprintf(path, sizeof(path), "%s", clean);
        HMENU sub = GetSubMenu(menu, i);
        if (sub) walk_menu(sub, path, depth + 1, ctx);
        else if (depth > 0 && is_on(menu, i)) { append_str(ctx, path); append_str(ctx, "\t\n"); ctx->count++; }
    }
}

uint64_t vein_list_menus(uint8_t *out, uint64_t cap) {
    HWND hw = vein_target();
    if (!hw) return 0;
    HMENU m = GetMenu(hw);
    if (!m) return 0;
    WinListCtx ctx = { .buf = malloc(LIST_ROOM) };
    walk_menu(m, "", 0, &ctx);
    return hand_over(&ctx, out, cap);
}

static UINT find_menu_id(HMENU menu, const char *prefix, const char *target, int depth) {
    if (!menu || depth > 2) return 0;
    int cnt = GetMenuItemCount(menu);
    for (int i = 0; i < cnt; i++) {
        char clean[LINE_ROOM], path[PATH_ROOM];
        if (!menu_words(menu, i, clean)) continue;
        if (prefix[0]) snprintf(path, sizeof(path), "%s > %s", prefix, clean);
        else snprintf(path, sizeof(path), "%s", clean);
        HMENU sub = GetSubMenu(menu, i);
        if (sub) { UINT id = find_menu_id(sub, path, target, depth + 1); if (id) return id; }
        else if (strcmp(path, target) == 0) return is_on(menu, i) ? GetMenuItemID(menu, i) : 0;
    }
    return 0;
}

int32_t vein_click_menu(const uint8_t *path, uint64_t len) {
    if (!path || len == 0 || len >= PATH_ROOM) return 0;
    HWND hw = vein_target();
    if (!hw) return 0;
    HMENU m = GetMenu(hw);
    if (!m) return 0;
    char target[PATH_ROOM]; memcpy(target, path, (size_t)len); target[len] = '\0';
    UINT id = find_menu_id(m, "", target, 0);
    if (id == 0 || id == (UINT)-1) return 0;
    return PostMessageW(hw, WM_COMMAND, (WPARAM)id, 0) ? 1 : 0;
}

// The app in front, or behind Vein while that is in front: the name of the program, its file, what its maker calls it, and the title of the window. The title is chosen by whatever it shows, so it may only make
// Vein more careful, as in the list of apps where nothing is pasted. A question mark stands for a program that cannot be told.
uint64_t vein_front_app(uint8_t *out, uint64_t cap) {
    char name[800], path[3200] = "", label[800], title[TITLE_ROOM], line[5600];
    WCHAR wide[1024];
    DWORD pid = 0;
    HWND hw = vein_target();
    if (hw) GetWindowThreadProcessId(hw, &pid);
    if (pid == 0) return 0;
    int known = vein_owner_name(hw, name, sizeof name) && vein_owner(hw, wide, 1024) && vein_to_utf8(wide, path, sizeof path);
    vein_owner_label(hw, label, sizeof label);
    vein_title(hw, title);
    int n = snprintf(line, sizeof line, "%s\t%s\t%s\t%s", known ? name : "?", path, label, title);
    if (n <= 0 || (size_t)n >= sizeof line) return 0;
    if (out && cap > 0) memcpy(out, line, (size_t)n < cap ? (size_t)n : (size_t)cap);
    return (uint64_t)n;
}
