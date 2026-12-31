// Open at login (HKCU Run) and single-instance mutex on Windows.
#include "vein_win.h"
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static HANDLE g_mutex;

int vein_switched_off(HKEY root, const WCHAR *name) {
    BYTE state[12] = { 0 };
    DWORD size = sizeof state;
    const WCHAR *sub = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
    return RegGetValueW(root, sub, name, RRF_RT_REG_BINARY, NULL, state, &size) == ERROR_SUCCESS && (state[0] & 1);
}

// What Windows runs when somebody signs in: this program, or the one beside its folder that opens it without a black window (`starter.c`).
// In quotes, or Windows tries `C:\Program.exe` for a path in `C:\Program Files`.
static int start_line(WCHAR *line, DWORD room) {
    static const WCHAR inside[] = L"\\program\\vein.exe", starter[] = L"\\Vein.exe";
    line[0] = L'"';
    DWORD len = GetModuleFileNameW(NULL, line + 1, room);
    if (len == 0 || len >= room) return 0;
    WCHAR *end = line + 1 + len, *tail = end - (ARRAYSIZE(inside) - 1);
    if (len > ARRAYSIZE(inside) && _wcsicmp(tail, inside) == 0) {
        wcscpy(tail, starter);
        if (GetFileAttributesW(line + 1) != INVALID_FILE_ATTRIBUTES) { wcscat(line, L"\" --hidden"); return 1; }
        wcscpy(tail, inside);
    }
    wcscpy(end, L"\"");
    return 1;
}

uint32_t vein_login(uint32_t want) {
    HKEY key = NULL;
    const WCHAR *sub = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    if (RegOpenKeyExW(HKEY_CURRENT_USER, sub, 0, KEY_READ | KEY_WRITE, &key) != ERROR_SUCCESS) return 3;
    LSTATUS wrote = ERROR_SUCCESS;
    if (want == 1) {
        WCHAR line[2048];
        if (!start_line(line, 2000)) { RegCloseKey(key); return 3; }
        wrote = RegSetValueExW(key, L"Vein", 0, REG_SZ, (const BYTE *)line, (DWORD)((wcslen(line) + 1) * sizeof(WCHAR)));
    } else if (want == 0) {
        RegDeleteValueW(key, L"Vein");
    }
    DWORD type = 0, size = 0;
    LSTATUS st = RegQueryValueExW(key, L"Vein", NULL, &type, NULL, &size);
    RegCloseKey(key);
    return wrote != ERROR_SUCCESS ? 3 : st != ERROR_SUCCESS ? 0 : vein_switched_off(HKEY_CURRENT_USER, L"Vein") ? 2 : 1;
}

WCHAR vein_window_name[64] = L"VeinTray";

int32_t vein_only(const uint8_t *s, size_t n) {
    // One Vein for each place of its data. The place itself does not fit into a name, so a number made of it stands for it (FNV-1a).
    uint64_t sum = 14695981039346656037ULL;
    for (size_t i = 0; s && i < n; i++) sum = (sum ^ (uint8_t)(s[i] == '\\' ? '/' : s[i] >= 'A' && s[i] <= 'Z' ? s[i] + 32 : s[i])) * 1099511628211ULL;
    WCHAR name[96];
    swprintf(vein_window_name, 64, L"VeinTray-%016llx", (unsigned long long)sum);
    swprintf(name, 96, L"Local\\app.vein.launcher.%016llx", (unsigned long long)sum);
    g_mutex = CreateMutexW(NULL, TRUE, name);
    // One that runs as administrator does not let an ordinary one look at it, and is there all the same.
    if (GetLastError() != (g_mutex ? ERROR_ALREADY_EXISTS : ERROR_ACCESS_DENIED)) return 1;
    if (g_mutex) CloseHandle(g_mutex);
    g_mutex = NULL;
    HWND first = FindWindowW(L"VeinTrayClass", vein_window_name);
    if (first) {
        DWORD pid = 0;
        GetWindowThreadProcessId(first, &pid);
        // Only the program that somebody just started may hand on the right to come to the front.
        AllowSetForegroundWindow(pid);
        PostMessageW(first, WM_APP + 7, 0, 0);
    }
    return 0;
}
