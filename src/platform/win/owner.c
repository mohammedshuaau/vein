// Whose window it is, and what stands in its title, told the same way for every part of Vein.
#include "vein_win.h"
#include <dwmapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int vein_program_path(DWORD pid, WCHAR *path, DWORD letters) {
    path[0] = 0;
    HANDLE process = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : NULL;
    if (!process) return 0;
    BOOL ok = QueryFullProcessImageNameW(process, 0, path, &letters);
    CloseHandle(process);
    if (!ok) path[0] = 0;
    return ok && path[0];
}

const WCHAR *vein_leaf(const WCHAR *path) { const WCHAR *cut = wcsrchr(path, L'\\'); return cut ? cut + 1 : path; }

typedef struct { DWORD host, found; } Inside;

static BOOL CALLBACK look_inside(HWND child, LPARAM given) {
    Inside *in = (Inside *)given;
    DWORD pid = 0;
    GetWindowThreadProcessId(child, &pid);
    if (pid && pid != in->host) { in->found = pid; return FALSE; }
    return TRUE;
}

// Apps of the Store stand in a frame that belongs to Windows. The app itself is the window inside it.
DWORD vein_owner(HWND window, WCHAR *path, DWORD letters) {
    DWORD pid = 0;
    path[0] = 0;
    if (window) GetWindowThreadProcessId(window, &pid);
    if (pid == 0 || pid == GetCurrentProcessId() || !vein_program_path(pid, path, letters)) return 0;
    if (_wcsicmp(vein_leaf(path), L"ApplicationFrameHost.exe") != 0) return pid;
    Inside in = { pid, 0 };
    EnumChildWindows(window, look_inside, (LPARAM)&in);
    return in.found && vein_program_path(in.found, path, letters) ? in.found : pid;
}

// Never leaves `out` without its end: text that does not fit is no text at all.
int vein_to_utf8(const WCHAR *wide, char *out, size_t room) {
    if (room == 0) return 0;
    if (!WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, (int)room, NULL, NULL)) out[0] = 0;
    return out[0] != 0;
}

int vein_owner_name(HWND window, char *out, size_t room) {
    WCHAR path[1024], name[1024];
    out[0] = 0;
    if (!vein_owner(window, path, 1024)) return 0;
    wcscpy(name, vein_leaf(path));
    WCHAR *end = wcsrchr(name, L'.');
    if (end) *end = 0;
    return vein_to_utf8(name, out, room);
}

// What the maker of a program calls it, such as "Google Chrome" for chrome.exe.
int vein_owner_label(HWND window, char *out, size_t room) {
    WCHAR path[1024], place[80], *name = NULL;
    struct { WORD language, page; } *said = NULL;
    UINT size = 0;
    DWORD unused, all;
    out[0] = 0;
    if (!vein_owner(window, path, 1024) || (all = GetFileVersionInfoSizeW(path, &unused)) == 0 || all > 1 << 20) return 0;
    void *facts = malloc(all);
    if (facts && GetFileVersionInfoW(path, 0, all, facts) && VerQueryValueW(facts, L"\\VarFileInfo\\Translation", (void **)&said, &size) && size >= sizeof *said) {
        _snwprintf(place, 80, L"\\StringFileInfo\\%04x%04x\\FileDescription", said->language, said->page);
        if (VerQueryValueW(facts, place, (void **)&name, &size) && size > 0) vein_to_utf8(name, out, room);
    }
    free(facts);
    return out[0] != 0;
}

int vein_title(HWND window, char *out) {
    WCHAR wide[TITLE_LETTERS];
    out[0] = 0;
    if (GetWindowTextW(window, wide, TITLE_LETTERS) <= 0 || !vein_to_utf8(wide, out, TITLE_ROOM)) return 0;
    for (char *p = out; *p; p++) if (*p == '\t' || *p == '\n' || *p == '\r') *p = ' ';
    return 1;
}

static int is_kind(HWND window, const WCHAR *one, const WCHAR *other) {
    WCHAR kind[64] = L"";
    GetClassNameW(window, kind, 64);
    return wcscmp(kind, one) == 0 || wcscmp(kind, other) == 0;
}

// On it nothing is in front. Behind the taskbar is: somebody clicked there, for example on Vein's icon.
static int is_desktop(HWND window) { return is_kind(window, L"Progman", L"WorkerW"); }
int vein_is_taskbar(HWND window) {
    // The second pair is the small window with the icons that do not fit.
    return is_kind(window, L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd") || is_kind(window, L"TopLevelWindowForXamlOverflow", L"NotifyIconOverflowWindow");
}

// Windows hides the windows of a resting app of the Store and those of the other virtual desktops in the same way. The second kind is open all the same.
static int is_resting(HWND window) {
    DWORD away = 0;
    WCHAR kind[64] = L"";
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &away, sizeof away)) || away == 0) return 0;
    GetClassNameW(window, kind, 64);
    return wcscmp(kind, L"ApplicationFrameWindow") == 0 || wcscmp(kind, L"Windows.UI.Core.CoreWindow") == 0;
}

int vein_is_plain(HWND window) {
    DWORD pid = 0;
    // First, because Windows asks the owner of a window for its title. Vein's own would be asked, and while Vein quits nobody there answers.
    GetWindowThreadProcessId(window, &pid);
    if (pid == 0 || pid == GetCurrentProcessId()) return 0;
    if (!IsWindowVisible(window) || GetWindow(window, GW_OWNER) || GetWindowTextLengthW(window) == 0 || is_desktop(window) || vein_is_taskbar(window)) return 0;
    if (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return 0;
    return !is_resting(window);
}

// Put away, or on another virtual desktop. Nobody sees it there.
int vein_is_away(HWND window) {
    DWORD cloaked = 0;
    return IsIconic(window) || (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked);
}

static int is_own(HWND window) { DWORD pid = 0; GetWindowThreadProcessId(window, &pid); return pid == GetCurrentProcessId(); }

static HWND g_before;
static volatile LONG g_from_taskbar;

// Whether nobody knows which window had the keyboard before Vein, because this visit began with a click beside the clock. That stays so after Vein is gone,
// until it is opened again or a shortcut is pressed in an app.
int vein_from_taskbar(void) {
    HWND front = GetForegroundWindow();
    return InterlockedCompareExchange(&g_from_taskbar, 0, 0) || (front && vein_is_taskbar(front));
}

void vein_note_shortcut(void) {
    HWND front = GetForegroundWindow();
    if (front && !is_own(front) && !vein_is_taskbar(front)) InterlockedExchange(&g_from_taskbar, 0);
}

static BOOL CALLBACK first_plain(HWND window, LPARAM given) {
    // Windows that always stay on top come first here, whoever is really in use.
    if (!vein_is_plain(window) || vein_is_away(window) || (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST)) return TRUE;
    *(HWND *)given = window;
    return FALSE;
}

static HWND topmost(void) {
    HWND found = NULL;
    // Windows are told from the top down.
    EnumWindows(first_plain, (LPARAM)&found);
    return found;
}

void vein_note_target(void) {
    HWND front = GetForegroundWindow();
    // Vein's only window that nobody sees belongs to its icon, and is in front after the menu there. A visible one is in front when somebody came back from
    // an app, and then that is the next window below.
    InterlockedExchange(&g_from_taskbar, front && (vein_is_taskbar(front) || (is_own(front) && !IsWindowVisible(front))));
    // While a window of Vein or the taskbar is in front already, the order of the others says which one was used last.
    if (front && (is_own(front) || vein_is_taskbar(front))) front = topmost();
    InterlockedExchangePointer((PVOID volatile *)&g_before, front);
}

HWND vein_target(void) {
    HWND front = GetForegroundWindow();
    // What was noted belongs to the visit of Vein that is going on. Behind the taskbar is whatever was used last.
    if (front && vein_is_taskbar(front)) return topmost();
    if (front && !is_own(front)) return is_desktop(front) ? NULL : front;
    HWND before = (HWND)InterlockedCompareExchangePointer((PVOID volatile *)&g_before, NULL, NULL);
    if (before && IsWindow(before) && is_desktop(before)) return NULL;
    return before && IsWindow(before) && vein_is_plain(before) && !vein_is_away(before) ? before : topmost();
}

// Windows 10 and 11 count a border of some pixels that nobody sees to a window. Without this, two windows beside each other would have a gap.
void vein_add_unseen_border(HWND window, int *x, int *y, int *w, int *h) {
    RECT all, seen;
    int left, top = 0, right, bottom;
    if (IsZoomed(window) || IsIconic(window)) {
        // It gets its border only once it has its own size again.
        UINT dpi = GetDpiForWindow(window);
        left = right = bottom = GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi) - 1;
    } else {
        if (!GetWindowRect(window, &all) || FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &seen, sizeof seen))) return;
        left = seen.left - all.left; top = seen.top - all.top; right = all.right - seen.right; bottom = all.bottom - seen.bottom;
    }
    if (left < 0 || top < 0 || right < 0 || bottom < 0 || left > 40 || top > 40 || right > 40 || bottom > 40) return;
    *x -= left; *y -= top; *w += left + right; *h += top + bottom;
}
