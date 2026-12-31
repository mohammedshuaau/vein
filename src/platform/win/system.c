// System controls (`SYS-01`..`SYS-26`) on Windows via Win32 APIs (zero shells).
#define COBJMACROS
#include "vein_win.h"
#include <powrprof.h>
#include <shellapi.h>
#include <objbase.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>

// The numbers of these parts of Windows, which its headers give only to C++.
static const GUID ALL_DEVICES = { 0xBCDE0395, 0xE52F, 0x467C, { 0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E } };
static const GUID DEVICE_LIST = { 0xA95664D2, 0x9614, 0x4F35, { 0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6 } };
static const GUID ENDPOINT_LEVEL = { 0x5CDF2C82, 0x841E, 0x4546, { 0x97, 0x22, 0x0C, 0xF7, 0x40, 0x78, 0x22, 0x9A } };

enum {
    SYS_SHUTDOWN = 1, SYS_RESTART = 2, SYS_SLEEP = 3, SYS_LOGOUT = 4, SYS_LOCK = 5, SYS_DARK_MODE = 6,
    SYS_DISPLAY_OFF = 7, SYS_STAGE_MANAGER = 8, SYS_MEDIA_PLAY = 9, SYS_MEDIA_NEXT = 10, SYS_MEDIA_PREV = 11,
    SYS_VOL_UP = 12, SYS_VOL_DOWN = 13, SYS_VOL_MUTE = 14, SYS_MIC_MUTE = 15, SYS_WIFI_TOGGLE = 16,
    SYS_EMPTY_TRASH = 17, SYS_EJECT_DISKS = 18, SYS_SHOW_DESKTOP = 19, SYS_DARK_ON = 20, SYS_DARK_OFF = 21,
    SYS_HIDDEN_FILES = 22, SYS_QUIT_FRONT = 23, SYS_QUIT_ALL = 24, SYS_RESTART_FRONT = 25,
    SYS_HIDE_FRONT = 26, SYS_HIDE_OTHERS = 27, SYS_SHOW_ALL = 28
};

static void enable_shutdown_priv(void) {
    HANDLE tok = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &tok)) return;
    TOKEN_PRIVILEGES tp;
    if (LookupPrivilegeValueW(NULL, SE_SHUTDOWN_NAME, &tp.Privileges[0].Luid)) {
        tp.PrivilegeCount = 1; tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        AdjustTokenPrivileges(tok, FALSE, &tp, 0, NULL, NULL);
    }
    CloseHandle(tok);
}

static int32_t send_vk(WORD vk) {
    INPUT in[2] = {0};
    in[0].type = INPUT_KEYBOARD; in[0].ki.wVk = vk;
    in[1].type = INPUT_KEYBOARD; in[1].ki.wVk = vk; in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    return SendInput(2, in, sizeof(INPUT)) == 2 ? 1 : 0;
}

static int32_t set_dark_mode_win(int mode) { // -1 toggle, 1 dark, 0 light
    HKEY key = NULL;
    const WCHAR *sub = L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
    if (RegOpenKeyExW(HKEY_CURRENT_USER, sub, 0, KEY_READ | KEY_WRITE, &key) != ERROR_SUCCESS) return 0;
    DWORD cur = 1, sz = sizeof(cur);
    RegQueryValueExW(key, L"AppsUseLightTheme", NULL, NULL, (BYTE *)&cur, &sz);
    DWORD next = mode < 0 ? (cur == 0 ? 1 : 0) : (mode == 1 ? 0 : 1);
    RegSetValueExW(key, L"AppsUseLightTheme", 0, REG_DWORD, (const BYTE *)&next, sizeof(next));
    RegSetValueExW(key, L"SystemUsesLightTheme", 0, REG_DWORD, (const BYTE *)&next, sizeof(next));
    RegCloseKey(key);
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet", SMTO_ABORTIFHUNG, 500, NULL);
    vein_post(EV_LOOK);
    return 1;
}

typedef struct { int op; DWORD keep; } Bulk;

static DWORD owner_of(HWND window) { WCHAR path[1024]; return window ? vein_owner(window, path, 1024) : 0; }

static BOOL CALLBACK win_bulk_cb(HWND hw, LPARAM lp) {
    Bulk *b = (Bulk *)lp;
    if (!vein_is_plain(hw)) return TRUE;
    if (b->op == SYS_QUIT_ALL) PostMessageW(hw, WM_CLOSE, 0, 0);
    else if (b->op == SYS_HIDE_OTHERS && !IsIconic(hw) && owner_of(hw) != b->keep) ShowWindowAsync(hw, SW_MINIMIZE);
    else if (b->op == SYS_SHOW_ALL && IsIconic(hw)) ShowWindowAsync(hw, SW_RESTORE);
    return TRUE;
}

static int32_t all_windows(int op) {
    Bulk b = { op, owner_of(vein_target()) };
    return EnumWindows(win_bulk_cb, (LPARAM)&b) ? 1 : 0;
}

// Turns the microphone that programs get by default off or on, and answers only for what it says afterwards.
static int32_t switch_mic(void) {
    HRESULT began = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    IMMDeviceEnumerator *all = NULL;
    IMMDevice *mic = NULL;
    IAudioEndpointVolume *level = NULL;
    BOOL was = FALSE, now = FALSE;
    int32_t ok = SUCCEEDED(CoCreateInstance(&ALL_DEVICES, NULL, CLSCTX_ALL, &DEVICE_LIST, (void **)&all))
        && SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(all, eCapture, eConsole, &mic))
        && SUCCEEDED(IMMDevice_Activate(mic, &ENDPOINT_LEVEL, CLSCTX_ALL, NULL, (void **)&level))
        && SUCCEEDED(IAudioEndpointVolume_GetMute(level, &was)) && SUCCEEDED(IAudioEndpointVolume_SetMute(level, !was, NULL))
        && SUCCEEDED(IAudioEndpointVolume_GetMute(level, &now)) && now == !was;
    if (level) IAudioEndpointVolume_Release(level);
    if (mic) IMMDevice_Release(mic);
    if (all) IMMDeviceEnumerator_Release(all);
    if (SUCCEEDED(began)) CoUninitialize();
    return ok;
}

int32_t vein_system_action(uint32_t action) {
    switch (action) {
        case SYS_LOCK: return LockWorkStation() ? 1 : 0;
        case SYS_SLEEP: enable_shutdown_priv(); return SetSuspendState(FALSE, FALSE, FALSE) ? 1 : 0;
        case SYS_LOGOUT: return ExitWindowsEx(EWX_LOGOFF, 0) ? 1 : 0;
        case SYS_RESTART: enable_shutdown_priv(); return ExitWindowsEx(EWX_REBOOT, 0) ? 1 : 0;
        case SYS_SHUTDOWN: enable_shutdown_priv(); return ExitWindowsEx(EWX_POWEROFF, 0) ? 1 : 0;
        case SYS_DARK_MODE: return set_dark_mode_win(-1);
        case SYS_DARK_ON: return set_dark_mode_win(1);
        case SYS_DARK_OFF: return set_dark_mode_win(0);
        case SYS_DISPLAY_OFF: return PostMessageW(HWND_BROADCAST, WM_SYSCOMMAND, SC_MONITORPOWER, (LPARAM)2) ? 1 : 0;
        case SYS_STAGE_MANAGER: return 0;
        case SYS_MEDIA_PLAY: return send_vk(VK_MEDIA_PLAY_PAUSE);
        case SYS_MEDIA_NEXT: return send_vk(VK_MEDIA_NEXT_TRACK);
        case SYS_MEDIA_PREV: return send_vk(VK_MEDIA_PREV_TRACK);
        case SYS_VOL_UP: return send_vk(VK_VOLUME_UP);
        case SYS_VOL_DOWN: return send_vk(VK_VOLUME_DOWN);
        case SYS_VOL_MUTE: return send_vk(VK_VOLUME_MUTE);
        case SYS_MIC_MUTE: return switch_mic();
        case SYS_EMPTY_TRASH: {
            // An empty one refuses to be emptied.
            SHQUERYRBINFO about = { .cbSize = sizeof about };
            if (SHQueryRecycleBinW(NULL, &about) == S_OK && about.i64NumItems == 0) return 1;
            return SHEmptyRecycleBinW(NULL, NULL, SHERB_NOCONFIRMATION | SHERB_NOPROGRESSUI) == S_OK ? 1 : 0;
        }
        case SYS_SHOW_DESKTOP: {
            // With them Windows would see another shortcut.
            if (!vein_keys_let_go()) return 0;
            INPUT in[4] = {0};
            in[0].type = INPUT_KEYBOARD; in[0].ki.wVk = VK_LWIN;
            in[1].type = INPUT_KEYBOARD; in[1].ki.wVk = 'D';
            in[2].type = INPUT_KEYBOARD; in[2].ki.wVk = 'D'; in[2].ki.dwFlags = KEYEVENTF_KEYUP;
            in[3].type = INPUT_KEYBOARD; in[3].ki.wVk = VK_LWIN; in[3].ki.dwFlags = KEYEVENTF_KEYUP;
            return SendInput(4, in, sizeof(INPUT)) == 4 ? 1 : 0;
        }
        case SYS_HIDDEN_FILES: {
            HKEY k = NULL;
            if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", 0, KEY_READ | KEY_WRITE, &k) != ERROR_SUCCESS) return 0;
            DWORD cur = 2, sz = sizeof(cur);
            RegQueryValueExW(k, L"Hidden", NULL, NULL, (BYTE *)&cur, &sz);
            DWORD next = (cur == 1) ? 2 : 1;
            RegSetValueExW(k, L"Hidden", 0, REG_DWORD, (const BYTE *)&next, sizeof(next));
            RegCloseKey(k);
            SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"ShellState", SMTO_ABORTIFHUNG, 500, NULL);
            return 1;
        }
        case SYS_QUIT_FRONT: { HWND hw = vein_target(); return hw && PostMessageW(hw, WM_CLOSE, 0, 0) ? 1 : 0; }
        case SYS_HIDE_FRONT: { HWND hw = vein_target(); return hw && ShowWindowAsync(hw, SW_MINIMIZE) ? 1 : 0; }
        case SYS_QUIT_ALL: case SYS_HIDE_OTHERS: case SYS_SHOW_ALL: return all_windows((int)action);
        default: return 0;
    }
}

typedef struct { char want[140]; int closed; } QuitWinCtx;

static BOOL CALLBACK quit_named_cb(HWND hw, LPARAM lp) {
    QuitWinCtx *ctx = (QuitWinCtx *)lp;
    if (!vein_is_plain(hw)) return TRUE;
    // By the program and not by the title: a page in a browser can be called anything.
    char name[800];
    if (!vein_owner_name(hw, name, sizeof name)) return TRUE;
    int same = _stricmp(name, ctx->want) == 0 || (vein_owner_label(hw, name, sizeof name) && _stricmp(name, ctx->want) == 0);
    if (same) { PostMessageW(hw, WM_CLOSE, 0, 0); ctx->closed = 1; }
    return TRUE;
}

int32_t vein_quit_app(const uint8_t *name, uint64_t len) {
    if (!name || len == 0 || len > 128) return 0;
    QuitWinCtx ctx = {0};
    for (uint64_t i = 0; i < len; i++) {
        char c = (char)name[i];
        ctx.want[i] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
    }
    ctx.want[len] = '\0';
    if (len > 4 && _stricmp(ctx.want + len - 4, ".exe") == 0) ctx.want[len - 4] = '\0';
    EnumWindows(quit_named_cb, (LPARAM)&ctx);
    return ctx.closed;
}
