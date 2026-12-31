// What is open and where, for saving a workspace, and putting windows back.
#define COBJMACROS
#include "vein_win.h"
#include <appmodel.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

enum { WHOLE = 10000, LINES_MAX = 128, PATH_MAX_W = 1024 };

typedef struct { char *text; size_t len, cap; int lines; } Lines;
typedef struct { const WCHAR *path; HWND found; } Wanted;

// Windows that have their place already, since the last call that began a new workspace. An app opens its windows one after the other, and each new one comes
// on top, so counting them anew would find the first one again.
static HWND g_placed[LINES_MAX];
static int g_placed_count;

static int is_placed(HWND window) { for (int i = 0; i < g_placed_count; i++) if (g_placed[i] == window) return 1; return 0; }

static int program_of(HWND window, WCHAR *path) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    return pid != GetCurrentProcessId() && vein_program_path(pid, path, PATH_MAX_W);
}

static unsigned part_of(long value, long whole) {
    long long part = whole <= 0 ? 0 : (long long)value * WHOLE / whole;
    return (unsigned)(part < 0 ? 0 : part > WHOLE ? WHOLE : part);
}

// The id of an app of the Store, or nothing for others.
static int store_id(HWND window, WCHAR *own, UINT32 room) {
    WCHAR path[PATH_MAX_W];
    // The frame around such an app belongs to Windows, so this looks inside.
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, vein_owner(window, path, PATH_MAX_W));
    int is = process && GetApplicationUserModelId(process, &room, own) == ERROR_SUCCESS;
    if (process) CloseHandle(process);
    return is;
}

// Such an app cannot be opened by its file, whose name changes with every version. So it is left out of what is saved.
static int is_packaged(HWND window) { WCHAR own[APPLICATION_USER_MODEL_ID_MAX_LENGTH + 1]; return store_id(window, own, ARRAYSIZE(own)); }

static BOOL CALLBACK add_window(HWND window, LPARAM given) {
    Lines *all = (Lines *)given;
    WCHAR path[PATH_MAX_W], name[MAX_PATH];
    if (all->lines >= LINES_MAX) return FALSE;
    if (!vein_is_plain(window) || vein_is_away(window) || !program_of(window, path) || _wcsicmp(vein_leaf(path), L"explorer.exe") == 0) return TRUE;
    // Several store apps share this one host, which cannot be opened by itself.
    if (_wcsicmp(vein_leaf(path), L"ApplicationFrameHost.exe") == 0 || is_packaged(window)) return TRUE;
    MONITORINFOEXW display;
    display.cbSize = sizeof display;
    if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), (MONITORINFO *)&display)) return TRUE;
    RECT at, part = display.rcWork;
    // As it is seen, without the border that Windows adds.
    if (IsZoomed(window)) at = part;
    else if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &at, sizeof at)) && !GetWindowRect(window, &at)) return TRUE;
    wcsncpy_s(name, MAX_PATH, vein_leaf(path), _TRUNCATE);
    WCHAR *dot = wcsrchr(name, L'.');
    if (dot) *dot = 0;
    WCHAR line[PATH_MAX_W + MAX_PATH + 128];
    int n = swprintf(line, sizeof line / sizeof *line, L"%ls\t%ls\t%ls\t%u\t%u\t%u\t%u\n", path, name, display.szDevice, part_of(at.left - part.left, part.right - part.left),
        part_of(at.top - part.top, part.bottom - part.top), part_of(at.right - at.left, part.right - part.left), part_of(at.bottom - at.top, part.bottom - part.top));
    if (n <= 0) return TRUE;
    int need = WideCharToMultiByte(CP_UTF8, 0, line, n, NULL, 0, NULL, NULL);
    if (need <= 0 || all->len + (size_t)need > all->cap) return FALSE;
    all->len += (size_t)WideCharToMultiByte(CP_UTF8, 0, line, n, all->text + all->len, need, NULL, NULL);
    all->lines++;
    return TRUE;
}

uint64_t vein_list_setup(uint8_t *out, uint64_t cap) {
    Lines all = { .cap = 256 * 1024 };
    all.text = malloc(all.cap);
    if (!all.text) return 0;
    EnumWindows(add_window, (LPARAM)&all);
    if (out && all.len <= cap) memcpy(out, all.text, all.len);
    free(all.text);
    return all.len;
}

static BOOL CALLBACK match_window(HWND window, LPARAM given) {
    Wanted *want = (Wanted *)given;
    WCHAR path[PATH_MAX_W];
    if (is_placed(window) || !vein_is_plain(window) || vein_is_away(window) || !program_of(window, path) || _wcsicmp(path, want->path) != 0) return TRUE;
    want->found = window;
    return FALSE;
}

// `store` is the id of an app that Windows keeps in no folder.
typedef struct { const WCHAR *path, *store; int asked, refused; } Quitting;

static int is_store_app(HWND window, const WCHAR *id) {
    WCHAR own[APPLICATION_USER_MODEL_ID_MAX_LENGTH + 1];
    return store_id(window, own, ARRAYSIZE(own)) && _wcsicmp(own, id) == 0;
}

// The program behind a shortcut of the Start menu, by which an app that was added by its name is known. 0 when it names none.
static int program_behind(WCHAR *path) {
    size_t n = wcslen(path);
    IShellLinkW *link = NULL;
    IPersistFile *file = NULL;
    WCHAR program[MAX_PATH] = L"";
    if (n < 4 || n >= PATH_MAX_W || _wcsicmp(path + n - 4, L".lnk") != 0) return 1;
    for (WCHAR *p = path; *p; p++) if (*p == L'/') *p = L'\\';
    HRESULT ready = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&link))) {
        if (SUCCEEDED(IShellLinkW_QueryInterface(link, &IID_IPersistFile, (void **)&file)) && SUCCEEDED(IPersistFile_Load(file, path, STGM_READ)))
            IShellLinkW_GetPath(link, program, MAX_PATH, NULL, 0);
        if (file) IPersistFile_Release(file);
        IShellLinkW_Release(link);
    }
    if (SUCCEEDED(ready)) CoUninitialize();
    return program[0] && wcscpy_s(path, PATH_MAX_W, program) == 0;
}

// Many windows for many things. A shortcut such as "Command Prompt" would close all of them, with what runs in them.
static int is_shell(const WCHAR *path) {
    static const WCHAR *const shells[] = {L"cmd.exe", L"powershell.exe", L"pwsh.exe", L"bash.exe", L"wsl.exe", L"conhost.exe", L"WindowsTerminal.exe"};
    for (size_t i = 0; i < ARRAYSIZE(shells); i++) if (_wcsicmp(vein_leaf(path), shells[i]) == 0) return 1;
    return 0;
}

static BOOL CALLBACK close_window(HWND window, LPARAM given) {
    Quitting *app = (Quitting *)given;
    WCHAR path[PATH_MAX_W];
    if (!vein_is_plain(window) || (app->store ? !is_store_app(window, app->store) : !program_of(window, path) || _wcsicmp(path, app->path) != 0)) return TRUE;
    if (!app->store && is_shell(path)) app->refused = 1;
    else if (PostMessageW(window, WM_CLOSE, 0, 0)) app->asked = 1; else app->refused = 1;
    return TRUE;
}

int32_t vein_quit_setup(const uint8_t *path, uint64_t path_len) {
    if (!path || path_len == 0 || path_len > 4096) return 0;
    static const WCHAR shelf[] = L"shell:AppsFolder\\";
    WCHAR program[PATH_MAX_W], *given = vein_utf8_to_wide(path, (size_t)path_len);
    int fits = given && wcscpy_s(program, PATH_MAX_W, given) == 0;
    free(given);
    if (!fits) return -1;
    Quitting app = { .path = program, .store = _wcsnicmp(program, shelf, ARRAYSIZE(shelf) - 1) == 0 ? program + ARRAYSIZE(shelf) - 1 : NULL };
    if (!app.store && !program_behind(program)) return -1;
    EnumWindows(close_window, (LPARAM)&app);
    return app.refused ? -1 : app.asked;
}

typedef struct { const WCHAR *name; RECT part; int found; } Display;

static BOOL CALLBACK match_display(HMONITOR monitor, HDC dc, LPRECT rect, LPARAM given) {
    (void)dc; (void)rect;
    Display *want = (Display *)given;
    MONITORINFOEXW info;
    info.cbSize = sizeof info;
    if (!GetMonitorInfoW(monitor, (MONITORINFO *)&info)) return TRUE;
    int same = wcscmp(info.szDevice, want->name) == 0;
    if (same || (!want->found && (info.dwFlags & MONITORINFOF_PRIMARY))) { want->part = info.rcWork; want->found = 1; }
    return !same;
}

int32_t vein_place_setup(const uint8_t *path, uint64_t path_len, const uint8_t *display, uint64_t display_len, uint32_t begins, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    if (!path || !display || path_len == 0 || path_len > 4096 || display_len > 256 || x > WHOLE || y > WHOLE || w == 0 || w > WHOLE || h == 0 || h > WHOLE) return 0;
    WCHAR *program = vein_utf8_to_wide(path, (size_t)path_len), *name = vein_utf8_to_wide(display, (size_t)display_len);
    Wanted want = { .path = program };
    if (begins) g_placed_count = 0;
    Display on = { .name = name };
    if (program && name) {
        EnumWindows(match_window, (LPARAM)&want);
        EnumDisplayMonitors(NULL, NULL, match_display, (LPARAM)&on);
    }
    int32_t done = 0;
    if (want.found && on.found) {
        long wide = on.part.right - on.part.left, high = on.part.bottom - on.part.top;
        int left = on.part.left + MulDiv(wide, (int)x, WHOLE), top = on.part.top + MulDiv(high, (int)y, WHOLE), w_px = MulDiv(wide, (int)w, WHOLE), h_px = MulDiv(high, (int)h, WHOLE);
        vein_add_unseen_border(want.found, &left, &top, &w_px, &h_px);
        // None of these may wait for an app that hangs. The second one is for a display with another scaling, where the app changes its size by itself first.
        ShowWindowAsync(want.found, SW_RESTORE);
        UINT how = SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS;
        done = SetWindowPos(want.found, NULL, left, top, w_px, h_px, how) && SetWindowPos(want.found, NULL, left, top, w_px, h_px, how) ? 1 : 0;
        if (done && x == 0 && y == 0 && w == WHOLE && h == WHOLE) ShowWindowAsync(want.found, SW_MAXIMIZE);
        if (done && g_placed_count < LINES_MAX) g_placed[g_placed_count++] = want.found;
    }
    free(program);
    free(name);
    return done;
}
