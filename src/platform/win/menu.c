// System tray icon and Windows dark-mode detection.
#include "vein_win.h"
#include <shellapi.h>
#include <stdlib.h>
#include <wchar.h>

static NOTIFYICONDATAW g_tray;
static WCHAR *g_lines;
static uint32_t g_lines_gen, g_picked;

// Lines of extensions come first. Their numbers begin at 1000, so none can be taken for one of Vein's own.
static void add_lines(HMENU menu) {
    if (!g_lines || !g_lines[0]) return;
    UINT at = 0;
    for (const WCHAR *row = g_lines; *row && at < 256; at++) {
        const WCHAR *end = wcschr(row, L'\n');
        size_t n = end ? (size_t)(end - row) : wcslen(row);
        WCHAR words[260];
        size_t used = 0;
        // An ampersand would underline the next letter.
        for (size_t i = 2; i < n && used < 256; i++) { words[used++] = row[i]; if (row[i] == L'&') words[used++] = L'&'; }
        words[used] = 0;
        if (n > 2) AppendMenuW(menu, row[0] == L'i' ? MF_STRING : MF_STRING | MF_GRAYED, 1000 + at, words);
        row = end ? end + 1 : row + n;
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
}
static HWND g_tray_hwnd;
static BOOL g_tray_shown, g_tray_wanted = TRUE;
static UINT g_taskbar_made;
// When another program took the keyboard from an open launcher, which closes it.
static ULONGLONG g_left;

static int g_side;

// The picture in the size that the taskbar shows now. Windows keeps a copy of its own, so the old one can go.
static void fresh_icon(void) {
    int side = vein_tray_side();
    if (g_tray.hIcon && side == g_side) return;
    HICON next = vein_own_icon(side), before = g_tray.hIcon;
    if (!next) return;
    g_tray.hIcon = next;
    g_side = side;
    if (g_tray_shown) Shell_NotifyIconW(NIM_MODIFY, &g_tray);
    if (before) DestroyIcon(before);
}

static void drop_icon(void) {
    if (g_tray_shown) Shell_NotifyIconW(NIM_DELETE, &g_tray);
    g_tray_shown = FALSE;
    if (g_tray.hIcon) DestroyIcon(g_tray.hIcon);
    g_tray.hIcon = NULL;
}

static LRESULT CALLBACK tray_proc(HWND hw, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_ACTIVATEAPP && !wp) g_left = IsWindowVisible(vein_panel_hwnd()) ? GetTickCount64() : 0;
    if (msg == WM_APP + 1) {
        // Of two quick clicks the second one opens it again, or Vein would only flash.
        if (lp == WM_LBUTTONDBLCLK) { g_left = 0; return 0; }
        // Pressing the button already took the keyboard and closed Vein, so letting it go must not open it again.
        if (lp == WM_LBUTTONUP) { if (IsWindowVisible(vein_panel_hwnd()) || GetTickCount64() - g_left > GetDoubleClickTime()) vein_post(EV_TOGGLE); return 0; }
        if (lp == WM_RBUTTONUP) {
            HMENU m = CreatePopupMenu();
            uint32_t gen = g_lines_gen;
            add_lines(m);
            AppendMenuW(m, MF_STRING, 1, L"Open Vein");
            AppendMenuW(m, MF_STRING, 2, L"Settings...");
            AppendMenuW(m, MF_SEPARATOR, 0, NULL);
            AppendMenuW(m, MF_STRING, 3, L"Quit Vein");
            POINT pt; GetCursorPos(&pt);
            SetForegroundWindow(hw);
            int pick = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hw, NULL);
            DestroyMenu(m);
            if (pick == 1) vein_post(EV_TOGGLE);
            else if (pick == 2) vein_post(EV_SETTINGS);
            else if (pick == 3) vein_post(EV_QUIT);
            else if (pick >= 1000) { g_picked = (gen << 8) | (uint32_t)(pick - 1000); vein_post(EV_MENU); }
            return 0;
        }
    } else if (msg == WM_APP + 7) {
        vein_post(EV_OPEN);
        return 0;
    } else if (g_taskbar_made && msg == g_taskbar_made) {
        // Explorer started again and knows no icons, or the scaling changed and the old one can still be there.
        drop_icon();
        fresh_icon();
        g_tray_shown = g_tray_wanted && Shell_NotifyIconW(NIM_ADD, &g_tray);
    } else if (msg == WM_DPICHANGED || msg == WM_DISPLAYCHANGE) {
        if (g_tray_shown) fresh_icon();
    } else if (msg == WM_DESTROY) {
        drop_icon();
    } else if (msg == WM_SETTINGCHANGE) {
        vein_post(EV_LOOK);
    } else if (vein_front_heard(msg, wp, lp)) {
        return TRUE;
    } else if (msg == WM_POWERBROADCAST && wp == PBT_APMSUSPEND) {
        vein_front_away(AWAY_SLEEP, 1);
    } else if (msg == WM_TIMECHANGE || (msg == WM_POWERBROADCAST && wp == PBT_APMRESUMEAUTOMATIC)) {
        if (msg == WM_POWERBROADCAST) vein_front_away(AWAY_SLEEP, 0);
        vein_post(EV_CLOCK);
    }
    return DefWindowProcW(hw, msg, wp, lp);
}

void vein_start(void) {
    if (g_tray_hwnd) return;
    WNDCLASSW wc; memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = tray_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"VeinTrayClass";
    RegisterClassW(&wc);
    g_taskbar_made = RegisterWindowMessageW(L"TaskbarCreated");
    g_tray_hwnd = CreateWindowW(wc.lpszClassName, vein_window_name, 0, 0, 0, 0, 0, NULL, NULL, wc.hInstance, NULL);
    if (!g_tray_hwnd) return;
    // An ordinary second start may ask this one to open, also when this one runs as administrator.
    ChangeWindowMessageFilterEx(g_tray_hwnd, WM_APP + 7, MSGFLT_ALLOW, NULL);
    // The same for the word that the task bar was made anew, after which the icon has to be put there again.
    ChangeWindowMessageFilterEx(g_tray_hwnd, g_taskbar_made, MSGFLT_ALLOW, NULL);
    vein_front_listen(g_tray_hwnd);
    memset(&g_tray, 0, sizeof(g_tray));
    g_tray.cbSize = sizeof(g_tray);
    g_tray.hWnd = g_tray_hwnd;
    g_tray.uID = 1;
    g_tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_tray.uCallbackMessage = WM_APP + 1;
    fresh_icon();
    vein_wear_icon();
    lstrcpynW(g_tray.szTip, L"Vein", ARRAYSIZE(g_tray.szTip));
    g_tray_shown = Shell_NotifyIconW(NIM_ADD, &g_tray);
}

// Narrator, NVDA and JAWS set this flag of the system.
uint32_t vein_reader_on(void) {
    static int test = -1;
    if (test < 0) test = getenv("VEIN_READER") != NULL;
    BOOL on = FALSE;
    return test || (SystemParametersInfoW(SPI_GETSCREENREADER, 0, &on, 0) && on);
}

// The window tells Narrator and the others itself.
int32_t vein_say(const uint8_t *words, size_t n) { (void)words; (void)n; return 0; }

uint32_t vein_is_dark(void) {
    DWORD val = 1, size = sizeof(val);
    const WCHAR *sub = L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
    if (RegGetValueW(HKEY_CURRENT_USER, sub, L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &val, &size) == ERROR_SUCCESS) {
        return val == 0 ? 1 : 0;
    }
    return 1;
}

static WCHAR g_icon_tip[64] = L"Vein";

// The hint of the icon has two parts: what the user chose for the icon, and what Vein shows now.
static int32_t show_tip(const WCHAR *text) {
    if (text[0]) _snwprintf(g_tray.szTip, ARRAYSIZE(g_tray.szTip) - 1, L"%ls\n%ls", g_icon_tip, text);
    else lstrcpynW(g_tray.szTip, g_icon_tip, ARRAYSIZE(g_tray.szTip));
    g_tray.szTip[ARRAYSIZE(g_tray.szTip) - 1] = 0;
    // A hidden icon gets its new hint when it comes back.
    return !g_tray_shown || Shell_NotifyIconW(NIM_MODIFY, &g_tray) ? 1 : 0;
}

int32_t vein_show_icon(uint32_t on) {
    if (!g_tray_hwnd) return 0;
    g_tray_wanted = on != 0;
    // Vein hides it as the last thing it does, so this is also where the picture is given back.
    if (on && !g_tray_shown) { fresh_icon(); g_tray_shown = Shell_NotifyIconW(NIM_ADD, &g_tray); }
    else if (!on) drop_icon();
    return g_tray_shown == (on != 0) ? 1 : 0;
}

static WCHAR g_tip_text[80];

int32_t vein_set_menu_text(const uint8_t *text, uint64_t len) {
    if (!g_tray_hwnd) return 0;
    int n = text && len > 0 && len < 300 ? MultiByteToWideChar(CP_UTF8, 0, (const char *)text, (int)len, g_tip_text, ARRAYSIZE(g_tip_text) - 1) : 0;
    g_tip_text[n > 0 ? n : 0] = 0;
    return show_tip(g_tip_text);
}

int32_t vein_set_menu_lines(const uint8_t *text, uint64_t len, uint32_t gen) {
    if (!g_tray_hwnd || len > 65536) return 0;
    WCHAR *next = calloc((size_t)len + 1, sizeof(WCHAR));
    if (!next) return 0;
    if (text && len > 0) MultiByteToWideChar(CP_UTF8, 0, (const char *)text, (int)len, next, (int)len);
    free(g_lines);
    g_lines = next;
    g_lines_gen = gen & 4095;
    return 1;
}

uint32_t vein_menu_picked(void) { return g_picked; }

int32_t vein_set_menu_icon(const uint8_t *icon, uint64_t len) {
    if (!g_tray_hwnd) return 0;
    WCHAR tip[64] = L"Vein";
    if (icon && len > 0 && len <= 48) {
        WCHAR wicon[48];
        int n = MultiByteToWideChar(CP_UTF8, 0, (const char *)icon, (int)len, wicon, 47);
        if (n > 0) { wicon[n] = 0; lstrcpynW(tip, L"Vein ", 64); lstrcatW(tip, wicon); }
    }
    lstrcpynW(g_icon_tip, tip, ARRAYSIZE(g_icon_tip));
    return show_tip(g_tip_text);
}

uint64_t vein_open_url_get(uint8_t *out, uint64_t cap) { (void)out; (void)cap; return 0; }
