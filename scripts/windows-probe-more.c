// More checks of the native parts for Windows: other programs that hang or lie about their name, the second start, open at login, and rights.
// The user's part of the registry is swapped for an empty one while open at login is tried.
#define COBJMACROS
#include "../src/platform/win/vein_win.h"
#include <aclapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint64_t vein_list_windows(uint8_t *out, uint64_t cap);
uint64_t vein_front_app(uint8_t *out, uint64_t cap);
int32_t vein_focus_window(const uint8_t *wid, uint64_t len);
int32_t vein_window_place(uint32_t packed);
int32_t vein_quit_app(const uint8_t *name, uint64_t len);
int32_t vein_quit_setup(const uint8_t *path, uint64_t path_len);
int32_t vein_only(const uint8_t *s, size_t n);
void vein_start(void);
int32_t vein_show_icon(uint32_t on);
uint32_t vein_next(void);
uint32_t vein_login(uint32_t want);
int32_t vein_own_folder(const uint8_t *s, size_t n, uint32_t hidden);
int32_t vein_move_new(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn);
int32_t vein_land_new(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn);
int32_t vein_carry_origin(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn);
int32_t vein_loosen(const uint8_t *s, size_t n);
int32_t vein_reveal(const uint8_t *s, size_t n);

#define T(s) (const uint8_t *)(s), strlen(s)
static int bad;
static char text[60000];
static void check(const char *what, int ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) bad = 1; fflush(stdout); }
static void pump(DWORD ms) {
    DWORD end = GetTickCount() + ms; MSG m;
    while (GetTickCount() < end) { while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(5); }
}

// Whoever may write there can be only the user, and nothing comes from the folder above.
static int only_mine(const WCHAR *path, int inherited) {
    PACL list = NULL; PSECURITY_DESCRIPTOR all = NULL; SECURITY_DESCRIPTOR_CONTROL how = 0; DWORD version;
    if (GetNamedSecurityInfoW(path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &list, NULL, &all) != ERROR_SUCCESS) return 0;
    int ok = list && list->AceCount == 1 && GetSecurityDescriptorControl(all, &how, &version) && (inherited || (how & SE_DACL_PROTECTED));
    LocalFree(all);
    return ok;
}

static LRESULT CALLBACK closes(HWND w, UINT m, WPARAM a, LPARAM b) { if (m == WM_DESTROY) { PostQuitMessage(0); return 0; } return DefWindowProcW(w, m, a, b); }

// The other program: a window with a very long title that names another app. With "hang" it never answers.
static int other(int hang) {
    WNDCLASSW c = { .lpfnWndProc = closes, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"VeinOther" };
    RegisterClassW(&c);
    static WCHAR title[400]; wcscpy(title, L"Notepad\t");
    for (int i = 8; i < 398; i++) title[i] = 0x4f60;
    CreateWindowExW(0, c.lpszClassName, title, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 200, 200, 400, 300, NULL, NULL, c.hInstance, NULL);
    if (hang) { pump(300); Sleep(8000); return 0; }
    // Not longer than the test, whatever happens to it.
    UINT_PTR end = SetTimer(NULL, 0, 20000, NULL);
    for (MSG m; GetMessageW(&m, NULL, 0, 0) > 0 && !(m.message == WM_TIMER && m.wParam == end);) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}

static HWND window_of(DWORD pid) {
    for (int i = 0; i < 60; i++) {
        for (HWND w = NULL; (w = FindWindowExW(NULL, w, L"VeinOther", NULL)) != NULL;) { DWORD own = 0; GetWindowThreadProcessId(w, &own); if (own == pid) return w; }
        Sleep(50);
    }
    return NULL;
}

static int start(const WCHAR *program, const WCHAR *word, PROCESS_INFORMATION *pi) {
    STARTUPINFOW si = { .cb = sizeof si }; WCHAR line[600]; _snwprintf(line, 600, L"\"%ls\" %ls", program, word);
    return CreateProcessW(NULL, line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, pi);
}

static int shortcut(const WCHAR *program, const WCHAR *at) {
    IShellLinkW *link = NULL; IPersistFile *file = NULL; int made = 0;
    HRESULT ready = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&link)) && SUCCEEDED(IShellLinkW_SetPath(link, program))
        && SUCCEEDED(IShellLinkW_QueryInterface(link, &IID_IPersistFile, (void **)&file))) made = SUCCEEDED(IPersistFile_Save(file, at, TRUE));
    if (file) IPersistFile_Release(file);
    if (link) IShellLinkW_Release(link);
    if (SUCCEEDED(ready)) CoUninitialize();
    return made;
}

// An app that somebody added to a workspace by its name is known by its shortcut, with the other separator as Vein writes it.
static void by_shortcut(const WCHAR *orchid) {
    WCHAR here[1000], at[1100]; char right[2000], wrong[2000];
    PROCESS_INFORMATION pi;
    GetCurrentDirectoryW(1000, here);
    _snwprintf(at, 1100, L"%ls\\Orchid.lnk", here); int made = shortcut(orchid, at); vein_to_utf8(at, right, sizeof right);
    _snwprintf(at, 1100, L"%ls\\Notes.lnk", here); made &= shortcut(L"C:\\Windows\\System32\\notepad.exe.none", at); vein_to_utf8(at, wrong, sizeof wrong);
    for (char *p = right; *p; p++) if (*p == '\\') *p = '/';
    if (!made || !start(orchid, L"other", &pi)) { check("an app with a shortcut was started", 0); return; }
    window_of(pi.dwProcessId);
    check("a shortcut to something else closes nothing", vein_quit_setup(T(wrong)) == 0 && WaitForSingleObject(pi.hProcess, 300) == WAIT_TIMEOUT);
    check("a shortcut closes the app behind it", vein_quit_setup(T(right)) == 1 && WaitForSingleObject(pi.hProcess, 3000) == WAIT_OBJECT_0);
    check("one that cannot be read is not called closed", vein_quit_setup(T("C:/none/Gone.lnk")) == -1);
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
}

static void others(const WCHAR *orchid) {
    char label[200]; HWND bar = FindWindowW(L"Shell_TrayWnd", NULL);
    if (bar) check("a program has the name its maker gave it", vein_owner_label(bar, label, sizeof label) && strstr(label, "Explorer"));
    PROCESS_INFORMATION pi;
    if (!start(orchid, L"other", &pi)) { check("another program was started", 0); return; }
    HWND w = window_of(pi.dwProcessId); char number[40]; snprintf(number, sizeof number, "%llu", (unsigned long long)(uintptr_t)w);
    keybd_event(VK_F24, 0, 0, 0); keybd_event(VK_F24, 0, KEYEVENTF_KEYUP, 0);
    check("another window is brought to the front", w && vein_focus_window(T(number)) == 1); pump(300);
    uint64_t n = vein_front_app((uint8_t *)text, sizeof text - 1); text[n] = 0;
    check("the app in front has the name of its program", !strncmp(text, "Orchid\t", 7) && strstr(text, "Orchid.exe"));
    n = vein_list_windows((uint8_t *)text, sizeof text - 1); text[n] = 0; char *at = strstr(text, number);
    check("a very long title is listed on one line", at && strstr(at, "Notepad \xe4\xbd\xa0"));
    check("a title does not make a window another app's", vein_quit_app(T("notepad")) == 0 && WaitForSingleObject(pi.hProcess, 300) == WAIT_TIMEOUT);
    check("it quits by the name of its program", vein_quit_app(T("orchid.exe")) == 1 && WaitForSingleObject(pi.hProcess, 3000) == WAIT_OBJECT_0);
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    if (!start(orchid, L"hang", &pi)) { check("a program that hangs was started", 0); return; }
    w = window_of(pi.dwProcessId); SetForegroundWindow(w); Sleep(600);
    snprintf(number, sizeof number, "%llu", (unsigned long long)(uintptr_t)w);
    DWORD began = GetTickCount();
    vein_focus_window(T(number));
    // Only this one is ever moved, never what somebody else has in front.
    if (GetForegroundWindow() == w && vein_target() == w) vein_window_place(1);
    vein_quit_app(T("orchid")); vein_list_windows((uint8_t *)text, sizeof text); vein_front_app((uint8_t *)text, sizeof text);
    DWORD took = GetTickCount() - began; printf("--   with a program that hangs: %lu ms\n", took);
    check("a program that hangs holds nothing up", took < 500);
    TerminateProcess(pi.hProcess, 0); CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
}

static void second(const WCHAR *orchid) {
    check("the first one runs", vein_only(T("C:/probe/vein.lock")) == 1);
    vein_start(); vein_show_icon(0); pump(100); while (vein_next()) {}
    PROCESS_INFORMATION pi; DWORD code = 9;
    if (start(orchid, L"second", &pi)) { WaitForSingleObject(pi.hProcess, 5000); GetExitCodeProcess(pi.hProcess, &code); CloseHandle(pi.hProcess); CloseHandle(pi.hThread); }
    pump(200); int opened = 0; for (uint32_t e; (e = vein_next()) != 0;) opened |= e == EV_OPEN;
    check("the second one ends and opens the first", code == 0 && opened);
    check("one with other data runs beside it", start(orchid, L"third", &pi) && WaitForSingleObject(pi.hProcess, 5000) == WAIT_OBJECT_0 && GetExitCodeProcess(pi.hProcess, &code) && code == 1);
}

static void login(void) {
    HKEY mine; const WCHAR *place = L"Software\\VeinProbe", *run = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    if (RegCreateKeyExW(HKEY_CURRENT_USER, place, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &mine, NULL) != ERROR_SUCCESS) { check("a registry of its own", 0); return; }
    HKEY inside; RegCreateKeyExW(mine, run, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &inside, NULL); RegCloseKey(inside);
    if (RegOverridePredefKey(HKEY_CURRENT_USER, mine) == ERROR_SUCCESS) {
        WCHAR kept[1200] = L"", own[1000]; DWORD size = sizeof kept; GetModuleFileNameW(NULL, own, 1000);
        check("open at login is off, then on", vein_login(2) == 0 && vein_login(1) == 1);
        RegGetValueW(HKEY_CURRENT_USER, run, L"Vein", RRF_RT_REG_SZ, NULL, kept, &size); size_t n = wcslen(own);
        check("its path stands in quotes", kept[0] == L'"' && !wcsncmp(kept + 1, own, n) && !wcscmp(kept + 1 + n, L"\""));
        BYTE off[12] = { 3 }; HKEY approved; vein_login(1);
        RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &approved, NULL);
        RegSetValueExW(approved, L"Vein", 0, REG_BINARY, off, sizeof off); RegCloseKey(approved);
        check("one that the user switched off is told so", vein_login(2) == 2 && vein_switched_off(HKEY_CURRENT_USER, L"Vein") && !vein_switched_off(HKEY_CURRENT_USER, L"Other"));
        check("and off again", vein_login(0) == 0);
        RegOverridePredefKey(HKEY_CURRENT_USER, NULL);
    } else check("a registry of its own", 0);
    RegCloseKey(mine); RegDeleteTreeW(HKEY_CURRENT_USER, place);
}

static void put(const WCHAR *path, const char *words) { HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); DWORD n; WriteFile(f, words, (DWORD)strlen(words), &n, NULL); CloseHandle(f); }

static void files(const WCHAR *here) {
    char utf[4000], from[4200], to[4200]; vein_to_utf8(here, utf, sizeof utf);
    CreateDirectoryW(L"work", NULL); snprintf(from, sizeof from, "%s\\work", utf);
    check("a folder is closed to others and hidden", vein_own_folder(T(from), 1) == 1 && only_mine(L"work", 0) && (GetFileAttributesW(L"work") & FILE_ATTRIBUTE_HIDDEN));
    put(L"work\\made.txt", "x"); check("so is what is made in it", only_mine(L"work\\made.txt", 1));
    put(L"plain.txt", "x"); snprintf(from, sizeof from, "%s\\work\\made.txt", utf); snprintf(to, sizeof to, "%s\\landed.txt", utf);
    check("what leaves it has the rights of its new place", vein_land_new(T(from), T(to)) == 1 && only_mine(L"landed.txt", 1) == only_mine(L"plain.txt", 1));
    // A long path, with a file that is only for reading in it.
    static WCHAR deep[1200]; _snwprintf(deep, 1200, L"\\\\?\\%ls\\deep", here); CreateDirectoryW(deep, NULL);
    for (int i = 0; i < 4; i++) { wcscat(deep, L"\\"); for (int k = 0; k < 90; k++) wcscat(deep, L"d"); CreateDirectoryW(deep, NULL); }
    static WCHAR file[1300], stream[1400]; _snwprintf(file, 1300, L"%ls\\read.txt", deep); put(file, "x"); SetFileAttributesW(file, FILE_ATTRIBUTE_READONLY);
    snprintf(from, sizeof from, "%s\\work\\..\\plain.txt", utf); snprintf(to, sizeof to, "%s//work/./moved.txt", utf);
    check("a path with steps upwards and double marks is understood", vein_move_new(T(from), T(to)) == 1 && GetFileAttributesW(L"work\\moved.txt") != INVALID_FILE_ATTRIBUTES && vein_move_new(T(to), T(from)) == 1);
    put(L"plain.txt:Zone.Identifier", "[ZoneTransfer]\r\nZoneId=3\r\n");
    snprintf(from, sizeof from, "%s\\plain.txt", utf); snprintf(to, sizeof to, "%s/deep", utf);
    _snwprintf(stream, 1400, L"%ls:Zone.Identifier", file); int carried = vein_carry_origin(T(from), T(to));
    check("the mark of the internet reaches a read-only file far down", carried == 1 && GetFileAttributesW(stream) != INVALID_FILE_ATTRIBUTES && (GetFileAttributesW(file) & FILE_ATTRIBUTE_READONLY));
    check("and it can be made ready for deleting", vein_loosen(T(to)) == 1 && !(GetFileAttributesW(file) & FILE_ATTRIBUTE_READONLY));
    // The folder has a name that no other window has, and only that window is closed.
    CreateDirectoryW(L"VeinProbeShown", NULL); put(L"VeinProbeShown\\this.txt", "x"); snprintf(to, sizeof to, "%s/VeinProbeShown/this.txt", utf);
    int shown = vein_reveal(T(to)); HWND w = NULL;
    for (int i = 0; i < 100 && !w; i++) { pump(50); for (HWND e = NULL; (e = FindWindowExW(NULL, e, L"CabinetWClass", NULL)) != NULL;) { WCHAR t[300] = L""; GetWindowTextW(e, t, 300); if (wcsstr(t, L"VeinProbeShown")) w = e; } }
    check("a file is shown in its folder, also with the other separator", shown == 1 && w); if (w) { PostMessageW(w, WM_CLOSE, 0, 0); pump(500); }
}

// Everything in a folder that this run made.
static void clear(const WCHAR *folder) {
    WCHAR *at = malloc(4000 * sizeof(WCHAR)); WIN32_FIND_DATAW one;
    _snwprintf(at, 4000, L"%ls\\*", folder); HANDLE all = FindFirstFileW(at, &one);
    if (all != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(one.cFileName, L".") || !wcscmp(one.cFileName, L"..")) continue;
            _snwprintf(at, 4000, L"%ls\\%ls", folder, one.cFileName);
            SetFileAttributesW(at, FILE_ATTRIBUTE_NORMAL);
            if (one.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) clear(at); else DeleteFileW(at);
        } while (FindNextFileW(all, &one));
        FindClose(all);
    }
    free(at); RemoveDirectoryW(folder);
}

int main(int count, char **words) {
    if (count > 1) {
        if (!strcmp(words[1], "other")) return other(0);
        if (!strcmp(words[1], "hang")) return other(1);
        if (!strcmp(words[1], "second")) return vein_only(T("c:\\PROBE\\vein.lock")) == 0 ? 0 : 1;
        // By hand, for an app of the Store: `windows-probe-more.exe quit shell:AppsFolder\ID`
        if (count > 2 && !strcmp(words[1], "quit")) { printf("%d\n", vein_quit_setup(T(words[2]))); return 0; }
        if (!strcmp(words[1], "third")) return vein_only(T("C:/other/vein.lock"));
    }
    WCHAR here[1000], own[1000], orchid[1100]; WCHAR first[900], long_here[1010]; GetCurrentDirectoryW(900, first);
    _snwprintf(here, 1000, L"%ls\\probe-%lu", first, GetCurrentProcessId()); if (!CreateDirectoryW(here, NULL) || !SetCurrentDirectoryW(here)) return 1;
     GetModuleFileNameW(NULL, own, 1000); _snwprintf(orchid, 1100, L"%ls\\Orchid.exe", here);
    if (!CopyFileW(own, orchid, FALSE)) { check("a copy with another name", 0); return 1; }
    others(orchid); by_shortcut(orchid); second(orchid); login(); files(here);
    // The other program of the last test can take a moment to let go of its file.
    Sleep(300); SetCurrentDirectoryW(first); _snwprintf(long_here, 1010, L"\\\\?\\%ls", here); clear(long_here);
    check("nothing is left behind", GetFileAttributesW(here) == INVALID_FILE_ATTRIBUTES);
    return bad;
}
