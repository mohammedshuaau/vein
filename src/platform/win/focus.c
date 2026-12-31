// Event-driven Windows Focus Mode app minimizing via SetWinEventHook (zero polling, zero admin password).
#include "vein_win.h"
#include <ctype.h>
#include <string.h>

static INIT_ONCE g_focus_once = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION g_focus_cs;
static HWINEVENTHOOK g_focus_hook = NULL;
static char g_focus_list[4096];
static size_t g_focus_list_len = 0;
static char g_blocked_name[256];
static size_t g_blocked_len = 0;

static BOOL CALLBACK init_focus_cs(PINIT_ONCE o, PVOID p, PVOID *c) {
    (void)o; (void)p; (void)c;
    InitializeCriticalSection(&g_focus_cs);
    return TRUE;
}

static void to_lower_ascii(char *s) {
    for (; *s; s++) *s = (char)tolower((unsigned char)*s);
}

static int is_protected_win_app(const char *low) {
    return strcmp(low, "vein") == 0 || strcmp(low, "explorer") == 0 ||
           strcmp(low, "taskmgr") == 0 || strcmp(low, "dwm") == 0 ||
           strcmp(low, "shellexperiencehost") == 0 || strcmp(low, "shellhost") == 0;
}

static int matches_win_focus(const char *low_exe, const char *low_label) {
    if (is_protected_win_app(low_exe)) return 0;
    const char *p = g_focus_list;
    const char *end = g_focus_list + g_focus_list_len;
    while (p < end) {
        const char *nl = (const char *)memchr(p, '\n', (size_t)(end - p));
        size_t n = nl ? (size_t)(nl - p) : (size_t)(end - p);
        if (n > 0 && n < 128) {
            char tok[128];
            memcpy(tok, p, n);
            tok[n] = '\0';
            if ((low_exe[0] && strstr(low_exe, tok)) || (low_label[0] && strstr(low_label, tok))) return 1;
        }
        if (!nl) break;
        p = nl + 1;
    }
    return 0;
}

static void check_hwnd_focus(HWND hwnd) {
    if (!hwnd || hwnd == vein_panel_hwnd()) return;
    char exe_utf8[800], label_utf8[800];
    if (!vein_owner_name(hwnd, exe_utf8, sizeof exe_utf8)) return;
    vein_owner_label(hwnd, label_utf8, sizeof label_utf8);
    char low_exe[800], low_label[800];
    strcpy(low_exe, exe_utf8); to_lower_ascii(low_exe);
    strcpy(low_label, label_utf8); to_lower_ascii(low_label);

    InitOnceExecuteOnce(&g_focus_once, init_focus_cs, NULL, NULL);
    EnterCriticalSection(&g_focus_cs);
    int hit = matches_win_focus(low_exe, low_label);
    if (hit) {
        const char *label = exe_utf8[0] ? exe_utf8 : (label_utf8[0] ? label_utf8 : "App");
        size_t n = strlen(label);
        if (n >= sizeof(g_blocked_name)) n = sizeof(g_blocked_name) - 1;
        memcpy(g_blocked_name, label, n);
        g_blocked_len = n;
    }
    LeaveCriticalSection(&g_focus_cs);
    if (hit) {
        ShowWindowAsync(hwnd, SW_MINIMIZE);
        vein_post(EV_FOCUS);
    }
}

static void CALLBACK focus_win_proc(HWINEVENTHOOK h, DWORD ev, HWND hwnd, LONG obj, LONG ch, DWORD tid, DWORD t) {
    (void)h; (void)ev; (void)obj; (void)ch; (void)tid; (void)t;
    check_hwnd_focus(hwnd);
}

int32_t vein_focus_apps(const uint8_t *names, size_t len) {
    InitOnceExecuteOnce(&g_focus_once, init_focus_cs, NULL, NULL);
    EnterCriticalSection(&g_focus_cs);
    if (!names || len == 0) {
        g_focus_list_len = 0;
        g_blocked_len = 0;
        if (g_focus_hook) {
            UnhookWinEvent(g_focus_hook);
            g_focus_hook = NULL;
        }
        LeaveCriticalSection(&g_focus_cs);
        return 1;
    }
    size_t n = len < sizeof(g_focus_list) - 1 ? len : sizeof(g_focus_list) - 1;
    memcpy(g_focus_list, names, n);
    g_focus_list[n] = '\0';
    to_lower_ascii(g_focus_list);
    g_focus_list_len = n;
    if (!g_focus_hook) {
        g_focus_hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, NULL,
                                       focus_win_proc, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    LeaveCriticalSection(&g_focus_cs);
    check_hwnd_focus(GetForegroundWindow());
    return g_focus_hook ? 1 : 0;
}

uint64_t vein_focus_blocked_name(uint8_t *out, size_t out_len) {
    InitOnceExecuteOnce(&g_focus_once, init_focus_cs, NULL, NULL);
    EnterCriticalSection(&g_focus_cs);
    uint64_t need = (uint64_t)g_blocked_len;
    if (out && out_len >= g_blocked_len && g_blocked_len > 0) {
        memcpy(out, g_blocked_name, g_blocked_len);
    }
    LeaveCriticalSection(&g_focus_cs);
    return need;
}
