// Checks the native parts for Windows on things of its own: a window, a secret, files and a program. Nothing of the user is moved or read.
// Built and run by scripts/test-windows.py.
#include "../src/platform/win/vein_win.h"
#include <dwmapi.h>
#include <stdio.h>
#include <string.h>

int32_t vein_window_place(uint32_t packed);
int32_t vein_window_place_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t gap);
uint64_t vein_list_windows(uint8_t *out, uint64_t cap);
uint64_t vein_front_app(uint8_t *out, uint64_t cap);
uint64_t vein_store_apps(uint8_t *out, uint64_t cap);
uint64_t vein_running_apps(uint8_t *out, uint64_t cap);
uint64_t vein_own_program(uint8_t *out, uint64_t cap);
int32_t vein_end_process(uint32_t number, const uint8_t *path, uint64_t len, uint32_t force);
int32_t vein_secret_set(const uint8_t *a, size_t an, const uint8_t *v, size_t vn);
uint64_t vein_secret_get(const uint8_t *a, size_t an, uint8_t *out, size_t room);
int32_t vein_secret_status(const uint8_t *a, size_t an);
int32_t vein_secret_del(const uint8_t *a, size_t an);
int32_t vein_move_new(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn);
int32_t vein_watch_file(const uint8_t *path, size_t n, uint32_t id);
void vein_watch_file_end(void);
uint32_t vein_next(void);
int32_t vein_battery_level(void);
uint32_t vein_is_dark(void);

void vein_clip_watch(uint32_t on);
uint32_t vein_clip_take(void);
uint64_t vein_clip_get(uint32_t which, uint8_t *out, size_t room);
uint64_t vein_clip_save_image(const uint8_t *s, size_t n, const uint8_t *t, size_t m);
uint64_t vein_clip_picture(const uint8_t *s, size_t n, uint32_t side, uint8_t *out, size_t room);
int32_t vein_copy(const uint8_t *s, size_t n);
int32_t vein_copy_secret(const uint8_t *s, size_t n);
int32_t vein_clip_put_files(const uint8_t *s, size_t n);
int32_t vein_clip_put_image(const uint8_t *s, size_t n);
uint64_t vein_copied_files(uint8_t *out, size_t room);
uint64_t vein_clip_read_secret(uint8_t *out, size_t room);

#define T(s) (const uint8_t *)(s), strlen(s)
static int bad;
static uint8_t buf[600000];
static void check(const char *what, int ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) bad = 1; fflush(stdout); }
static void pump(DWORD ms) {
    DWORD end = GetTickCount() + ms; MSG m;
    while (GetTickCount() < end) { while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(5); }
}
static void put(const char *path, const char *text) { FILE *f = fopen(path, "wb"); if (f) { fputs(text, f); fclose(f); } }
static int reads(const char *path, const char *text) { char b[64] = {0}; FILE *f = fopen(path, "rb"); if (!f) return 0; (void)!fread(b, 1, 63, f); fclose(f); return !strcmp(b, text); }

// Another program copies: the same calls, but not through Vein's own code, so that it is not taken for Vein's.
static void other(UINT format, const void *data, size_t size, UINT mark) {
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, size);
    memcpy(GlobalLock(mem), data, size); GlobalUnlock(mem);
    if (!OpenClipboard(NULL)) return;
    EmptyClipboard(); SetClipboardData(format, mem);
    if (mark) { HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 4); SetClipboardData(mark, m); }
    CloseClipboard();
}
static uint32_t heard(void) {
    for (int i = 0; i < 60; i++) { uint32_t e; while ((e = vein_next())) if (e == EV_CLIP) return vein_clip_take(); Sleep(10); }
    return 99;
}
// A marked copy is told, and nothing of it.
static int told_only(void) { return heard() == 4 && vein_clip_get(0, NULL, 0) == 0; }
static int text_is(uint32_t which, const char *text) { uint64_t n = vein_clip_get(which, buf, sizeof buf); return n == strlen(text) && !memcmp(buf, text, n); }

// A window station has a clipboard of its own, so that of the user is neither read nor changed.
static void clipboard(void) {
    HWINSTA room = GetProcessWindowStation(); USEROBJECTFLAGS seen = { 0 };
    // Over ssh it has none that anyone sees. Otherwise one is made, and without it nothing is touched.
    if (!GetUserObjectInformationW(room, UOI_FLAGS, &seen, sizeof seen, NULL) || (seen.dwFlags & WSF_VISIBLE)) {
        room = CreateWindowStationW(NULL, 0, WINSTA_ALL_ACCESS, NULL);
        HDESK desk = room && SetProcessWindowStation(room) ? CreateDesktopW(L"VeinProbe", NULL, NULL, 0, GENERIC_ALL, NULL) : NULL;
        if (!desk || !SetThreadDesktop(desk)) { check("a clipboard of its own", 0); printf("--   error %lu\n", GetLastError()); return; }
    }
    other(CF_UNICODETEXT, L"old", 8, 0);
    while (vein_next()) {}
    vein_clip_watch(1); Sleep(100);
    check("what was there before is not taken", vein_next() == 0 && vein_clip_take() == 0);
    other(CF_UNICODETEXT, L"Orchid \x00e9 \x4f60", 22, 0);
    check("a copied text is heard", heard() == 1 && text_is(0, "Orchid \xc3\xa9 \xe4\xbd\xa0"));
    other(CF_UNICODETEXT, L"no end", 12, 0); check("a text without an end gets one from Windows", heard() == 1 && text_is(0, "no en"));
    static WCHAR many[600000]; for (int i = 0; i < 600000; i++) many[i] = L'x';
    other(CF_UNICODETEXT, many, 400000 * 2, 0); check("a long text", heard() == 1 && vein_clip_get(0, NULL, 0) == 399999);
    other(CF_UNICODETEXT, many, sizeof many, 0); check("of a text that is too long only that it is there", told_only());
    other(CF_UNICODETEXT, L"secret", 14, RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing")); check("the first mark of password managers", told_only());
    other(CF_UNICODETEXT, L"secret", 14, RegisterClipboardFormatW(L"CanIncludeInClipboardHistory")); check("the second", told_only());
    other(CF_UNICODETEXT, L"secret", 14, RegisterClipboardFormatW(L"Clipboard Viewer Ignore")); check("the third", told_only() && vein_clip_take() == 0);
    // Four pixels by two: red, green, blue, white, and black below. The lowest row comes first, and a row ends on a multiple of four.
    struct { BITMAPINFOHEADER h; uint8_t p[24]; } dib = { .h = { .biSize = 40, .biWidth = 4, .biHeight = 2, .biPlanes = 1, .biBitCount = 24 }, .p = { [12] = 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255 } };
    other(CF_DIB, &dib, sizeof dib, 0);
    uint64_t size = heard() == 3 ? vein_clip_save_image(T("clip.png"), T("clip.thumb")) : 0;
    check("a copied picture is kept as a PNG", size == (4ull << 32 | 2) && vein_clip_picture(T("clip.png"), 72, buf, sizeof buf) == size && !memcmp(buf, "\xff\0\0\xff\0\xff\0\xff\0\0\xff\xff\xff\xff\xff\xff\0\0\0\xff", 20));
    FILE *f = fopen("clip.thumb", "rb"); size_t got = f ? fread(buf, 1, sizeof buf, f) : 0; if (f) fclose(f);
    check("and a small one for the list", got == 72 * 72 * 4 && !memcmp(buf + (35 * 72 + 34) * 4, "\xff\0\0\xff\0\xff\0\xff", 8) && buf[3] == 0);
    dib.h.biClrUsed = 0xffffffff; other(CF_DIB, &dib, sizeof dib, 0); check("a picture whose numbers are wrong is refused", told_only());
    dib.h.biClrUsed = 0; dib.h.biWidth = 60000; dib.h.biHeight = 60000; other(CF_DIB, &dib, sizeof dib, 0);
    check("and one that is larger than it is", heard() != 3 || vein_clip_save_image(T("bad.png"), T("bad.thumb")) == 0);
    check("a picture is put back", vein_clip_put_image(T("clip.png")) == 1 && IsClipboardFormatAvailable(CF_BITMAP) && IsClipboardFormatAvailable(RegisterClipboardFormatW(L"PNG")));
    check("its own copy does not come back", heard() == 99);
    put("words.png", "only words in here"); check("what is no picture is not offered as one", vein_clip_put_image(T("words.png")) == 0);
    WCHAR here[MAX_PATH]; char list[MAX_PATH * 4], one[MAX_PATH * 3]; GetFullPathNameW(L"clip.png", MAX_PATH, here, NULL); WideCharToMultiByte(CP_UTF8, 0, here, -1, one, sizeof one, NULL, NULL);
    snprintf(list, sizeof list, "%s\nC:\\not\\there", one);
    check("files are put back, those that exist", vein_clip_put_files(T(list)) == 1);
    uint64_t n = vein_copied_files(buf, sizeof buf); check("and read when asked", n == strlen(one) && !memcmp(buf, one, n));
    HANDLE h = OpenClipboard(NULL) ? GetClipboardData(CF_HDROP) : NULL; size_t drop = h ? GlobalSize(h) : 0; if (h) memcpy(buf, GlobalLock(h), drop);
    if (h) GlobalUnlock(h); CloseClipboard(); static uint8_t copy[8192]; memcpy(copy, buf, drop < sizeof copy ? drop : 0); while (vein_next()) {}
    other(CF_HDROP, copy, drop, 0); check("copied files are heard", heard() == 2 && text_is(0, one));
    check("text is put back", vein_copy(T("key \xc3\xa9\n")) == 1 && heard() == 99); n = vein_clip_read_secret(buf, sizeof buf); check("and read as a key", n >= 6 && !memcmp(buf, "key \xc3\xa9", 6));
    check("a secret carries the marks for others", vein_copy_secret(T("hush")) == 1 && heard() == 99 && IsClipboardFormatAvailable(RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing"))
        && IsClipboardFormatAvailable(RegisterClipboardFormatW(L"CanUploadToCloudClipboard")) && IsClipboardFormatAvailable(RegisterClipboardFormatW(L"CanIncludeInClipboardHistory")));
    n = vein_clip_read_secret(buf, sizeof buf); check("and is still the text", n == 4 && !memcmp(buf, "hush", 4));
    vein_clip_watch(0); while (vein_next()) {}
    other(CF_UNICODETEXT, L"after", 12, 0); Sleep(200); check("nothing is heard once it is off", vein_next() == 0);
    vein_clip_watch(1); other(CF_UNICODETEXT, L"again", 12, 0); check("and it can be turned on again", heard() == 1 && text_is(0, "again")); vein_clip_watch(0);
    remove("clip.png"); remove("clip.thumb"); remove("words.png"); remove("bad.png"); remove("bad.thumb");
}

// The window that is moved belongs to another run of this program. Vein moves the windows of others, so without one of its own the window of
// whoever uses the computer would be moved.
static int stand_here(void) {
    WNDCLASSW c = { .lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"VeinProbe" };
    RegisterClassW(&c);
    HWND own = CreateWindowExW(0, L"VeinProbe", L"Vein probe window", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 200, 200, 700, 500, NULL, NULL, c.hInstance, NULL);
    // A key press of our own is what lets a program ask for the front.
    keybd_event(VK_F24, 0, 0, 0); keybd_event(VK_F24, 0, KEYEVENTF_KEYUP, 0);
    SetForegroundWindow(own);
    pump(6000);
    return 0;
}

static HWND window_of(DWORD pid) {
    for (int i = 0; i < 60; i++) {
        HWND w = FindWindowW(L"VeinProbe", L"Vein probe window"); DWORD whose = 0;
        if (w) GetWindowThreadProcessId(w, &whose);
        if (w && whose == pid) return w;
        Sleep(50);
    }
    return NULL;
}

// Asked before every single move, because someone can come back to the computer in the middle.
static int mine(HWND own) { return own && GetForegroundWindow() == own && vein_target() == own; }

// What people see of a window. Around it Windows counts a border that nobody sees.
static void seen(HWND own, RECT *r) { if (FAILED(DwmGetWindowAttribute(own, DWMWA_EXTENDED_FRAME_BOUNDS, r, sizeof *r))) GetWindowRect(own, r); }

static void moving(void) {
    WCHAR self[MAX_PATH], line[MAX_PATH + 20]; GetModuleFileNameW(NULL, self, MAX_PATH); wsprintfW(line, L"\"%s\" window", self);
    STARTUPINFOW si = { .cb = sizeof si }; PROCESS_INFORMATION pi = { 0 };
    CreateProcessW(NULL, line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    HWND own = window_of(pi.dwProcessId);
    Sleep(400);
    if (!mine(own)) printf("--   windows are not moved: the test window is not in front\n");
    else {
        MONITORINFO mi = { .cbSize = sizeof mi }; GetMonitorInfoW(MonitorFromWindow(own, MONITOR_DEFAULTTONEAREST), &mi);
        RECT a = mi.rcWork, r, before; int half = (a.right - a.left) / 2; GetWindowRect(own, &before);
        if (mine(own)) vein_window_place(1); Sleep(200); seen(own, &r);
        check("left half", r.left == a.left && r.top == a.top && r.right == a.left + half && r.bottom == a.bottom);
        if (mine(own)) vein_window_place(16); Sleep(200); GetWindowRect(own, &r); check("and back", EqualRect(&r, &before));
        if (mine(own)) vein_window_place(2 | (10u << 16)); Sleep(200); seen(own, &r);
        check("right half with a gap", r.left == a.left + half + 10 && r.right == a.right - 10 && r.top == a.top + 10);
        if (mine(own)) vein_window_place_rect(2500, 2500, 5000, 5000, 0); Sleep(200); seen(own, &r);
        check("a place of the user's own", r.right - r.left == half && r.left == a.left + (a.right - a.left) / 4);
        uint64_t n = vein_front_app(buf, sizeof buf - 1); buf[n] = 0; check("the app in front is told", strstr((char *)buf, "windows-probe") != NULL);
        n = vein_list_windows(buf, sizeof buf - 1); buf[n] = 0; check("the window is listed", strstr((char *)buf, "Vein probe window") != NULL);
    }
    TerminateProcess(pi.hProcess, 0); CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
}

uint64_t vein_family_memory(uint32_t number);

int main(int count, char **words) {
    if (count > 1 && !strcmp(words[1], "window")) { SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); return stand_here(); }
    if (count > 1 && !strcmp(words[1], "clipboard")) { clipboard(); return bad; }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    moving();

    DWORD began = GetTickCount();
    uint64_t n = vein_store_apps(buf, sizeof buf - 1); printf("--   reading them took %lu ms, again ", GetTickCount() - began);
    began = GetTickCount(); vein_store_apps(buf, sizeof buf - 1); printf("%lu ms\n", GetTickCount() - began); buf[n < sizeof buf ? n : 0] = 0;
    check("apps of the Store are found", n > 0 && strchr((char *)buf, '!') && strchr((char *)buf, '\t'));
    n = vein_running_apps(buf, sizeof buf - 1); check("running apps are answered", n < sizeof buf);
    n = vein_own_program(buf, sizeof buf - 1); buf[n] = 0; check("its own program is known", strstr((char *)buf, "windows-probe") != NULL);

    char name[64]; snprintf(name, sizeof name, "probe-%lu", GetCurrentProcessId());
    check("no secret at first", vein_secret_status(T(name)) == 0);
    check("a secret is kept", vein_secret_set(T(name), T("orchid")) == 1 && vein_secret_status(T(name)) == 1);
    n = vein_secret_get(T(name), buf, 100); check("and read again", n == 6 && !memcmp(buf, "orchid", 6));
    vein_secret_del(T(name)); check("and gone when deleted", vein_secret_status(T(name)) == 0);

    put("probe-a.txt", "one"); put("probe-b.txt", "two");
    check("moving never replaces", vein_move_new(T("probe-a.txt"), T("probe-b.txt")) != 1 && reads("probe-b.txt", "two") && reads("probe-a.txt", "one"));
    check("moving to a free name", vein_move_new(T("probe-a.txt"), T("probe-c.txt")) == 1 && reads("probe-c.txt", "one"));
    WCHAR full[MAX_PATH]; char path[MAX_PATH * 3]; GetFullPathNameW(L"probe-c.txt", MAX_PATH, full, NULL);
    WideCharToMultiByte(CP_UTF8, 0, full, -1, path, sizeof path, NULL, NULL);
    while (vein_next()) {}
    int on = vein_watch_file(T(path), 7); Sleep(200); uint32_t quiet = vein_next(); put("probe-c.txt", "changed"); Sleep(400);
    check("a changed file is noticed", on == 1 && quiet == 0 && vein_next() != 0); vein_watch_file_end();
    remove("probe-b.txt"); remove("probe-c.txt");

    STARTUPINFOW si = { .cb = sizeof si }; PROCESS_INFORMATION pi; WCHAR line[] = L"C:\\Windows\\System32\\PING.EXE -n 30 127.0.0.1";
    if (CreateProcessW(NULL, line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        uint64_t child = vein_family_memory(pi.dwProcessId), family = vein_family_memory(GetCurrentProcessId());
        check("the memory of a program counts what it started", child > 100000 && family > child && family < 1ull << 32 && vein_family_memory(0) == 0);
        check("a number that belongs to another program is left alone", vein_end_process(pi.dwProcessId, T("C:\\other.exe"), 1) == 0 && WaitForSingleObject(pi.hProcess, 100) == WAIT_TIMEOUT);
        check("its own child is ended", vein_end_process(pi.dwProcessId, T("C:\\Windows\\System32\\PING.EXE"), 1) == 1 && WaitForSingleObject(pi.hProcess, 3000) == WAIT_OBJECT_0);
        CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    } else check("a program was started", 0);
    printf("ok   battery %d, dark %u\n", vein_battery_level(), vein_is_dark());
    return bad;
}
