// What runs, what starts at login, ending a program, and the Recycle Bin.
// The version, size and use of apps are not told here, because an app is known by its shortcut in the Start menu.
#define COBJMACROS
#include "vein_win.h"
#include <shellapi.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

enum { WIDE_MAX = 1024, LINE_WIDE = 4096, TEXT_MAX_BYTES = 512 * 1024 };

typedef struct { char *text; size_t len; DWORD seen[512]; int count; } Text;

static void plain(WCHAR *text) { for (; *text; text++) if (*text < 32 || *text == 127) *text = L' '; }

static void add_line(Text *all, const WCHAR *line) {
    int need = WideCharToMultiByte(CP_UTF8, 0, line, -1, NULL, 0, NULL, NULL);
    if (need <= 1 || all->len + (size_t)need > TEXT_MAX_BYTES) return;
    WideCharToMultiByte(CP_UTF8, 0, line, -1, all->text + all->len, need, NULL, NULL);
    all->len += (size_t)need - 1;
}

static uint64_t answer(Text *all, uint8_t *out, uint64_t cap) {
    uint64_t len = all->len;
    if (out && len <= cap) memcpy(out, all->text, len);
    free(all->text);
    return len;
}

uint64_t vein_app_facts(const uint8_t *path, uint64_t path_len, uint32_t deep, uint8_t *out, uint64_t cap) {
    (void)path; (void)path_len; (void)deep; (void)out; (void)cap;
    return 0;
}

// Nobody can tell here, so nothing is taken for left over.
int32_t vein_app_known(const uint8_t *id, uint64_t id_len, const uint8_t *except, uint64_t except_len) { (void)id; (void)id_len; (void)except; (void)except_len; return 1; }

static BOOL CALLBACK add_app(HWND window, LPARAM given) {
    Text *all = (Text *)given;
    WCHAR path[WIDE_MAX], line[LINE_WIDE];
    if (all->count >= 512 || !vein_is_plain(window)) return TRUE;
    // Of an app of the Store the frame belongs to Windows, and all of them share it.
    DWORD pid = vein_owner(window, path, WIDE_MAX);
    for (int i = 0; i < all->count; i++) if (all->seen[i] == pid) return TRUE;
    if (!pid || _wcsicmp(vein_leaf(path), L"ApplicationFrameHost.exe") == 0) return TRUE;
    all->seen[all->count++] = pid;
    if (swprintf(line, LINE_WIDE, L"%lu\t0\t%ls\t\n", (unsigned long)pid, path) > 0) add_line(all, line);
    return TRUE;
}

uint64_t vein_running_apps(uint8_t *out, uint64_t cap) {
    Text all = { .text = malloc(TEXT_MAX_BYTES) };
    if (!all.text) return 0;
    EnumWindows(add_app, (LPARAM)&all);
    return answer(&all, out, cap);
}

static void add_run_key(Text *all, HKEY root, int who, const WCHAR *shown) {
    HKEY key;
    if (RegOpenKeyExW(root, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_READ, &key) != ERROR_SUCCESS) return;
    for (DWORD i = 0; i < 256; i++) {
        WCHAR name[256], line[LINE_WIDE];
        WCHAR value[WIDE_MAX + 1];
        DWORD name_len = 256, bytes = WIDE_MAX * sizeof(WCHAR), type = 0;
        LSTATUS got = RegEnumValueW(key, i, name, &name_len, NULL, &type, (BYTE *)value, &bytes);
        if (got == ERROR_NO_MORE_ITEMS) break;
        if (got != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) continue;
        value[bytes / sizeof(WCHAR)] = 0;
        int state = vein_switched_off(root, name) ? 2 : 1;
        plain(name);
        plain(value);
        if (swprintf(line, LINE_WIDE, L"%d\t%d\t%ls\t%ls\t%ls\\%ls\n", who, state, name, value, shown, name) > 0) add_line(all, line);
    }
    RegCloseKey(key);
}

uint64_t vein_login_programs(const uint8_t *home, uint64_t home_len, uint8_t *out, uint64_t cap) {
    (void)home; (void)home_len;
    Text all = { .text = malloc(TEXT_MAX_BYTES) };
    if (!all.text) return 0;
    add_run_key(&all, HKEY_CURRENT_USER, 0, L"HKCU\\Run");
    add_run_key(&all, HKEY_LOCAL_MACHINE, 1, L"HKLM\\Run");
    return answer(&all, out, cap);
}

static BOOL CALLBACK close_own(HWND window, LPARAM given) {
    WCHAR path[WIDE_MAX];
    if (IsWindowVisible(window) && !GetWindow(window, GW_OWNER) && vein_owner(window, path, WIDE_MAX) == (DWORD)given) PostMessageW(window, WM_CLOSE, 0, 0);
    return TRUE;
}

int32_t vein_end_process(uint32_t number, const uint8_t *path, uint64_t path_len, uint32_t force) {
    if (!path || path_len == 0 || path_len > 4096 || number <= 4 || number == GetCurrentProcessId()) return -1;
    WCHAR now[WIDE_MAX], *wanted = vein_utf8_to_wide(path, (size_t)path_len);
    DWORD len = WIDE_MAX;
    int32_t done = -1;
    HANDLE process = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, number);
    if (!process) done = GetLastError() == ERROR_INVALID_PARAMETER ? 0 : -1;
    else if (wanted && QueryFullProcessImageNameW(process, 0, now, &len)) {
        if (_wcsicmp(now, wanted) != 0) done = 0;
        else if (!force) { EnumWindows(close_own, (LPARAM)number); done = 1; }
        else if (TerminateProcess(process, 1)) done = 1;
    }
    if (process) CloseHandle(process);
    free(wanted);
    return done;
}

// Windows has uninstallers, so the app manager removes nothing here.
uint64_t vein_trash(const uint8_t *path, uint64_t path_len, uint8_t *out, uint64_t cap) {
    (void)path; (void)path_len;
    if (out && cap >= 3) memcpy(out, "-2\t", 3);
    return 3;
}

// Calculator, Terminal, Settings and other apps of the Store have no shortcut in the Start menu's folders. Their ids have a "!".
uint64_t vein_store_apps(uint8_t *out, uint64_t cap) {
    Text all = { calloc(1, TEXT_MAX_BYTES), 0, { 0 }, 0 };
    if (!all.text) return 0;
    HRESULT began = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    IShellItem *folder = NULL;
    IEnumShellItems *list = NULL;
    if (SUCCEEDED(SHGetKnownFolderItem(&FOLDERID_AppsFolder, KF_FLAG_DEFAULT, NULL, &IID_IShellItem, (void **)&folder))
        && SUCCEEDED(IShellItem_BindToHandler(folder, NULL, &BHID_EnumItems, &IID_IEnumShellItems, (void **)&list))) {
        IShellItem *one = NULL;
        while (IEnumShellItems_Next(list, 1, &one, NULL) == S_OK) {
            WCHAR *id = NULL, *name = NULL, line[LINE_WIDE];
            if (SUCCEEDED(IShellItem_GetDisplayName(one, SIGDN_PARENTRELATIVEPARSING, &id)) && wcschr(id, L'!')
                && SUCCEEDED(IShellItem_GetDisplayName(one, SIGDN_NORMALDISPLAY, &name)) && wcslen(id) + wcslen(name) + 3 < LINE_WIDE) {
                plain(id); plain(name);
                swprintf(line, LINE_WIDE, L"%ls\t%ls\n", id, name);
                add_line(&all, line);
            }
            CoTaskMemFree(id);
            CoTaskMemFree(name);
            IShellItem_Release(one);
        }
    }
    if (list) IEnumShellItems_Release(list);
    if (folder) IShellItem_Release(folder);
    if (SUCCEEDED(began)) CoUninitialize();
    return answer(&all, out, cap);
}
