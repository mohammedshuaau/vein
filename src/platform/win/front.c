// Which app is in front, told by Windows. Every change is kept with its time until Vein reads it, because the computer may sleep in between.
#include "vein_win.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

#define FRONT_ROOM 8192

static SRWLOCK g_front_lock = SRWLOCK_INIT;
static HWINEVENTHOOK g_front_hook;
static char g_front[FRONT_ROOM];
static size_t g_front_len;
static char g_front_last[256];
static int g_front_known;
static int g_front_gone;

// The file name of the program without its ending, and what its maker calls it, because people write either. Empty for Vein, the lock screen and what cannot
// be read.
static void front_name(HWND hwnd, char *out, size_t room, char *label, size_t label_room) {
    label[0] = 0;
    if (vein_owner_name(hwnd, out, room) && (_stricmp(out, "LockApp") == 0 || _stricmp(out, "LogonUI") == 0)) out[0] = 0;
    if (out[0]) vein_owner_label(hwnd, label, label_room);
    for (char *p = label; *p; p++) if (*p == '\t' || *p == '\n' || *p == '\r') *p = ' ';
}

static void note_front(HWND hwnd) {
    char name[200], label[300], line[560];
    label[0] = 0;
    if (g_front_gone) name[0] = 0; else front_name(hwnd, name, sizeof(name), label, sizeof(label));
    AcquireSRWLockExclusive(&g_front_lock);
    int news = !g_front_known || strcmp(name, g_front_last) != 0;
    if (news) {
        g_front_known = 1;
        snprintf(g_front_last, sizeof(g_front_last), "%s", name);
        int n = snprintf(line, sizeof(line), "%s%lld\t%s\t%s", g_front_len ? "\n" : "", (long long)time(NULL), name, label);
        if (n > 0 && (size_t)n < sizeof(line) && g_front_len + (size_t)n < FRONT_ROOM) { memcpy(g_front + g_front_len, line, (size_t)n); g_front_len += (size_t)n; }
    }
    ReleaseSRWLockExclusive(&g_front_lock);
    if (news) vein_post(EV_FRONT);
}

static void CALLBACK front_proc(HWINEVENTHOOK hook, DWORD event, HWND hwnd, LONG object, LONG child, DWORD thread, DWORD when) {
    (void)hook; (void)event; (void)object; (void)child; (void)thread; (void)when;
    note_front(hwnd);
}

// Called by the window of the tray icon, which hears about sleep. The reasons are kept also while nobody counts.
void vein_front_away(int why, int on) {
    g_front_gone = on ? g_front_gone | why : g_front_gone & ~why;
    if (g_front_hook) note_front(GetForegroundWindow());
}

// GUID_CONSOLE_DISPLAY_STATE, written out so that no other library is needed.
static const GUID display_state = {0x6fe69556, 0x704a, 0x47a0, {0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47}};

int vein_front_heard(UINT message, WPARAM wp, LPARAM lp) {
    // WM_WTSSESSION_CHANGE: 7 is locked, 8 is unlocked.
    if (message == 0x02B1) {
        if (wp == 7 || wp == 8) vein_front_away(AWAY_LOCKED, wp == 7);
        return 1;
    }
    if (message != WM_POWERBROADCAST || wp != PBT_POWERSETTINGCHANGE || !lp) return 0;
    const POWERBROADCAST_SETTING *now = (const POWERBROADCAST_SETTING *)lp;
    if (memcmp(&now->PowerSetting, &display_state, sizeof(GUID)) == 0 && now->DataLength >= 1) vein_front_away(AWAY_DARK, now->Data[0] == 0);
    return 1;
}

void vein_front_listen(HWND window) {
    RegisterPowerSettingNotification(window, &display_state, DEVICE_NOTIFY_WINDOW_HANDLE);
    HMODULE sessions = LoadLibraryExW(L"wtsapi32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!sessions) return;
    typedef BOOL(WINAPI * Register)(HWND, DWORD);
    Register ask = (Register)(void *)GetProcAddress(sessions, "WTSRegisterSessionNotification");
    if (ask) ask(window, 0);
}

int32_t vein_watch_front(uint32_t on) {
    if (g_front_hook) { UnhookWinEvent(g_front_hook); g_front_hook = NULL; }
    AcquireSRWLockExclusive(&g_front_lock);
    g_front_len = 0;
    g_front_known = 0;
    ReleaseSRWLockExclusive(&g_front_lock);
    if (!on) return 1;
    g_front_hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, NULL, front_proc, 0, 0, WINEVENT_OUTOFCONTEXT);
    if (!g_front_hook) return 0;
    note_front(GetForegroundWindow());
    return 1;
}

uint64_t vein_front_take(uint8_t *out, uint64_t cap) {
    AcquireSRWLockExclusive(&g_front_lock);
    uint64_t need = g_front_len;
    if (out && need > 0 && cap >= need) { memcpy(out, g_front, need); g_front_len = 0; }
    ReleaseSRWLockExclusive(&g_front_lock);
    return need;
}
