// Event queue and UTF-8 helpers on Windows.
#include "vein_win.h"
#include <stdlib.h>
#include <string.h>

static SRWLOCK g_lock = SRWLOCK_INIT;
static uint32_t g_queue[64];
static uint32_t g_len;

WCHAR *vein_utf8_to_wide(const uint8_t *s, size_t n) {
    if (!s || n == 0) return NULL;
    int need = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)s, (int)n, NULL, 0);
    if (need <= 0) return NULL;
    WCHAR *out = (WCHAR *)calloc((size_t)need + 1, sizeof(WCHAR));
    if (!out) return NULL;
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)s, (int)n, out, need);
    out[need] = 0;
    return out;
}

// Only a window of this program. A folder called "vein" in the file manager has the same title.
HWND vein_panel_hwnd(void) {
    for (HWND hw = NULL; (hw = FindWindowExW(NULL, hw, L"BloodUiWindowClass", L"Vein")) != NULL;) {
        DWORD pid = 0;
        GetWindowThreadProcessId(hw, &pid);
        if (pid == GetCurrentProcessId()) return hw;
    }
    return NULL;
}

// Windows has a font with icons of its own.
int32_t vein_symbol_font(void) { return -1; }

// Showing a window does not give it the keyboard here. A program may ask for it right after its shortcut was pressed.
uint32_t vein_take_front(void) {
    HWND hw = vein_panel_hwnd();
    if (!hw || !IsWindowVisible(hw)) return 0;
    vein_note_target();
    if (GetForegroundWindow() != hw) SetForegroundWindow(hw);
    return 1;
}

int32_t vein_wake_fd(void) { return -1; }

void vein_post(uint32_t event) {
    AcquireSRWLockExclusive(&g_lock);
    int have = 0;
    for (uint32_t i = 0; i < g_len; i++) if (g_queue[i] == event) have = 1;
    if (!have && g_len < 64) g_queue[g_len++] = event;
    ReleaseSRWLockExclusive(&g_lock);
    HWND hw = vein_panel_hwnd();
    if (hw) PostMessageW(hw, WM_NULL, 0, 0);
}

uint32_t vein_next(void) {
    AcquireSRWLockExclusive(&g_lock);
    uint32_t ev = 0;
    if (g_len > 0) {
        ev = g_queue[0];
        g_len--;
        memmove(g_queue, g_queue + 1, g_len * sizeof(g_queue[0]));
    }
    ReleaseSRWLockExclusive(&g_lock);
    return ev;
}
