// Checks of the native parts for pictures of apps, Vein's icon, passwords, keywords, dragging out and dictation.
//   windows-probe-parts.exe quiet [TARGET...]   needs no desktop. Pictures go into the folder `icons` as raw dots
//   windows-probe-parts.exe desk                takes the pointer and the keyboard for some seconds, and touches only windows of its own
//   windows-probe-parts.exe speech FILE.wav [LANGUAGE]   writes down a recording. The microphone is never opened
#define COBJMACROS
#include "../src/platform/win/vein_win.h"
#include "../src/platform/win/expand.h"
#include "../src/platform/win/expand_ring.h"
#include <objbase.h>
#include <ole2.h>
#include <psapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint64_t vein_app_picture(const uint8_t *target, size_t n, uint32_t side, uint8_t *out, size_t room);
int32_t vein_drag_out(uint32_t kind, const uint8_t *data, size_t n);
IDataObject *vein_drag_data(uint32_t kind, const uint8_t *data, size_t n);
uint64_t vein_ask_secret(const uint8_t *title, size_t tn, const uint8_t *words, size_t wn, uint8_t *out, uint64_t room);
int32_t vein_expand_watch(const uint8_t *words, size_t n, uint32_t ask);
uint64_t vein_expand_found(uint8_t *out, uint64_t room);
int32_t vein_erase(uint32_t count);
int32_t vein_dictate(uint32_t how, const uint8_t *language, size_t n);
uint64_t vein_spoken_words(uint8_t *out, uint64_t room);
void vein_start(void);
int32_t vein_show_icon(uint32_t on);
uint32_t vein_next(void);

#define T(s) (const uint8_t *)(s), strlen(s)
static int bad;
static uint8_t dots[256 * 256 * 4];
static void check(const char *what, int ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) bad = 1; fflush(stdout); }
static double now(void) { LARGE_INTEGER t, f; QueryPerformanceCounter(&t); QueryPerformanceFrequency(&f); return (double)t.QuadPart * 1000.0 / (double)f.QuadPart; }
static void pump(DWORD ms) {
    ULONGLONG end = GetTickCount64() + ms; MSG m;
    while (GetTickCount64() < end) { while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(2); }
}
static void save(const char *name, uint32_t w, uint32_t h) {
    char path[100]; snprintf(path, sizeof path, "icons/%s-%ux%u.rgba", name, w, h);
    FILE *f = fopen(path, "wb"); if (f) { fwrite(dots, 4, (size_t)w * h, f); fclose(f); }
}
static void put(const WCHAR *path, const char *words) { HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); DWORD n; WriteFile(f, words, (DWORD)strlen(words), &n, NULL);
    CloseHandle(f); }

// Letters -------------------------------------------------------------------------------------------------------------------------------------------------
static int typed(const char *letters, const ExpandWords *all, ExpandRing *r) {
    int hit = -1;
    for (const char *p = letters; *p; p++) { if (*p == '<') expand_back(r); else expand_add(r, (uint16_t)*p, all->longest); hit = expand_match(r, all); }
    return hit;
}
static int ends(const char *letters, const ExpandWords *all, const char *with) {
    ExpandRing r = { 0 }; int hit = typed(letters, all, &r);
    if (hit < 0) return with == NULL;
    const ExpandWord *w = &all->words[hit];
    if (!with || w->len != strlen(with)) return 0;
    for (int i = 0; i < w->len; i++) if (w->units[i] != (uint8_t)with[i]) return 0;
    return 1;
}
static void logic(void) {
    ExpandWords all; static char many[60000]; ExpandRing r = { 0 };
    check("keywords are read, with either end of a line", expand_read_words(T("btw\r\n;sig\nmysig\n;s\nx\n\n"), &all) && all.count == 4 && all.longest == 5);
    check("a keyword counts at the end of what was typed", ends("oh btw", &all, "btw") && ends("btw", &all, "btw") && ends("btw ", &all, NULL));
    check("one that begins with a letter needs the beginning of a word", ends("xbtw", &all, NULL) && ends("9btw", &all, NULL) && ends("(btw", &all, "btw"));
    check("also when what stood before was already dropped", ends("abcdefbtw", &all, NULL) && ends("abc de btw", &all, "btw") && ends("aamysig", &all, NULL));
    check("one that begins with a sign does not", ends("abc;sig", &all, ";sig"));
    check("large and small letters differ", ends("BTW", &all, NULL) && ends("Btw", &all, NULL));
    check("backspace takes one letter back", ends("btx<w", &all, "btw") && ends("<<btw", &all, "btw"));
    free(all.words);
    expand_read_words(T("sig\n;sig\n g\nmy;sig"), &all);
    check("the longest keyword wins", ends("my;sig", &all, "my;sig") && ends(" ;sig", &all, ";sig"));
    free(all.words);
    // An emoji takes two units, and backspace takes both.
    expand_read_words(T("\xf0\x9f\x98\x80z\n\xc3\xbc" "ber"), &all);
    expand_add(&r, 0xD83D, all.longest); expand_add(&r, 0xDE00, all.longest); expand_add(&r, 'q', all.longest); expand_back(&r); expand_add(&r, 'z', all.longest);
    int face = expand_match(&r, &all); expand_back(&r); expand_back(&r);
    check("emoji are letters too", all.count == 2 && face >= 0 && r.len == 0);
    expand_forget(&r); const uint16_t uber[4] = { 0xFC, 'b', 'e', 'r' }; for (int i = 0; i < 4; i++) expand_add(&r, uber[i], all.longest);
    check("so are letters with dots", expand_match(&r, &all) >= 0);
    expand_forget(&r); int clean = 1; for (size_t i = 0; i < sizeof r; i++) clean &= ((uint8_t *)&r)[i] == 0;
    check("nothing stays after forgetting", clean); free(all.words);
    check("broken text and wrong lengths are left out", expand_read_words(T("\xff\xfe\nab\xc3\n\xed\xa0\x80z\na\nok"), &all) && all.count == 1); free(all.words);
    many[0] = 0; for (int i = 0; i < 1100; i++) { char one[60]; snprintf(one, sizeof one, "zz%040d\n", i); strcat(many, one); }
    expand_read_words(T(many), &all); expand_forget(&r); typed("zz000000000000000000000000000000000000000", &all, &r);
    double began = now(); int sum = 0; for (int i = 0; i < 1000; i++) sum += expand_match(&r, &all) + expand_half(&r, &all);
    printf("--   1,000 keywords, compared after a letter: %.1f us\n", now() - began);
    check("no more than 1,000 keywords", all.count == 1000 && sum == 0); free(all.words);
    many[0] = 0; for (int i = 0; i < 48; i++) strcat(many, "a"); strcat(many, "\n"); for (int i = 0; i < 49; i++) strcat(many, "b");
    expand_read_words(T(many), &all); check("48 letters fit and 49 do not", all.count == 1 && all.longest == 48); free(all.words);
}

static int after(WCHAR accent, WCHAR letter, const WCHAR *with) { WCHAR out[4] = { letter }; int n = vein_after_accent(accent, out, 1);
    return n == (int)wcslen(with) && !wcsncmp(out, with, (size_t)n); }

static void layouts(void) {
    check("an accent joins its letter, and stands alone before others", after(L'^', L'e', L"\u00ea") && after(0xB4, L'E',
        L"\u00c9") && after(L'"', L'u', L"\u00fc") && after(L'~', L'n', L"\u00f1") && after(L'\'', L't', L"'t") && after(L'^', L' ', L"^"));
    // Only where a session has none of its own user, because another keyboard would appear in the settings of whoever sits there.
    DWORD session = 1; ProcessIdToSessionId(GetCurrentProcessId(), &session); if (session != 0) return;
    HWND w = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 10, 10, HWND_MESSAGE, NULL, NULL, NULL);
    HKL before = GetKeyboardLayout(0), world = LoadKeyboardLayoutW(L"00020409", KLF_ACTIVATE | KLF_NOTELLSHELL), german = LoadKeyboardLayoutW(L"00000407", KLF_NOTELLSHELL);
    WCHAR out[8] = L"", dead = 0;
    if (!world || !german) { printf("--   no other keyboards here\n"); return; }
    int first = vein_letters_of('6', 7, 1, 0, 0, 0, w, &dead, out, 8), waits = dead != 0, n = vein_letters_of('E', 18, 0, 0, 0, 0, w, &dead, out, 8);
    check("an accent and its letter become one", first == 0 && waits && n == 1 && out[0] == 0xEA && !dead);
    vein_letters_of(VK_OEM_7, 40, 0, 0, 0, 0, w, &dead, out, 8); n = vein_letters_of('T', 20, 0, 0, 0, 0, w, &dead, out, 8);
    check("an accent before another letter stands alone", n == 2 && out[1] == 't');
    ActivateKeyboardLayout(german, 0); dead = 0;
    n = vein_letters_of('Q', 16, 0, 1, 1, 0, w, &dead, out, 8); int at = n == 1 && out[0] == '@';
    check("AltGr writes its signs", at);
    n = vein_letters_of('A', 30, 0, 0, 0, 1, w, &dead, out, 8); int large = n == 1 && out[0] == 'A';
    check("Caps Lock writes large letters", large);
    ActivateKeyboardLayout(before, 0); UnloadKeyboardLayout(world); UnloadKeyboardLayout(german); DestroyWindow(w);
}

// Pictures ------------------------------------------------------------------------------------------------------------------------------------------------
static int shortcut(const WCHAR *program, const WCHAR *icon, const WCHAR *at) {
    IShellLinkW *link = NULL; IPersistFile *file = NULL; int made = 0;
    if (SUCCEEDED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&link)) && SUCCEEDED(IShellLinkW_SetPath(link,
        program)) && (!icon || SUCCEEDED(IShellLinkW_SetIconLocation(link, icon, 0)))
        && SUCCEEDED(IShellLinkW_QueryInterface(link, &IID_IPersistFile, (void **)&file))) made = SUCCEEDED(IPersistFile_Save(file, at, TRUE));
    if (file) IPersistFile_Release(file);
    if (link) IShellLinkW_Release(link);
    return made;
}
static uint64_t picture(const char *target, uint32_t side) { return vein_app_picture(T(target), side, dots, sizeof dots); }
static int nothing(const char *target) { double began = now(); uint64_t got = picture(target, 64); double took = now() - began; if (took > 100) printf("--   %s: %.0f ms\n", target, took);
    return got == 0 && took < 100; }

static void pictures(int count, char **targets) {
    static const char *const more[] = { "C:/Windows/explorer.exe", "C:\\Windows\\win.ini", "C:/Windows", "work/Editor.lnk" };
    WCHAR here[900], file[1000]; char utf[3000], path[3100]; GetCurrentDirectoryW(900, here); vein_to_utf8(here, utf, sizeof utf);
    CreateDirectoryW(L"icons", NULL); CreateDirectoryW(L"work", NULL);
#define HERE(name) (_snwprintf(file, 1000, L"%ls\\work\\%ls", here, name), file)
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    check("a shortcut was made", shortcut(L"C:\\Windows\\regedit.exe", NULL, HERE(L"Editor.lnk")) && shortcut(L"\\\\no-such-host\\share\\a.exe",
        NULL, HERE(L"Far.lnk")) && shortcut(L"C:\\Windows\\regedit.exe", L"\\\\no-such-host\\share\\a.ico", HERE(L"FarIcon.lnk")));
    CoUninitialize();
    put(HERE(L"Far.url"), "[InternetShortcut]\r\nURL=https://example.com\r\nIconFile=\\\\no-such-host\\share\\a.ico\r\nIconIndex=0\r\n");
        put(HERE(L"Near.url"), "[InternetShortcut]\r\nURL=https://example.com\r\n");
    for (int i = 0; i < count + (int)ARRAYSIZE(more); i++) {
        const char *target = i < count ? targets[i] : more[i - count]; char name[40];
        if (!strncmp(target, "work/", 5)) { snprintf(path, sizeof path, "%s/%s", utf, target); target = path; }
        for (uint32_t side = 32; side <= 256; side *= 2) {
            memset(dots, 0x77, sizeof dots); double began = now(); uint64_t got = picture(target, side); double took = now() - began;
            uint32_t w = (uint32_t)(got >> 32), h = (uint32_t)got, solid = 0, clear = 0;
            for (uint32_t k = 0; k < w * h; k++) { solid += dots[k * 4 + 3] == 255; clear += dots[k * 4 + 3] == 0; }
            printf("--   %s at %u: %ux%u, %u solid, %u clear, %.1f ms\n", i < count ? target : more[i - count], side, w, h, solid, clear, took);
            if (side == 64) check("has a picture", w && h && w <= side && h <= side && solid);
            snprintf(name, sizeof name, "%02d", i); if (got) save(name, w, h);
        }
    }
    check("a path on another computer is not asked", nothing("\\\\no-such-host\\share\\a.exe") && nothing("//no-such-host/share/a.exe") &&
        nothing("\\\\?\\UNC\\no-such-host\\share\\a.exe") && nothing("file://no-such-host/a.exe"));
    snprintf(path, sizeof path, "%s/work/Far.lnk", utf); int none = nothing(path); snprintf(path, sizeof path, "%s/work/FarIcon.lnk", utf); none &= nothing(path);
        snprintf(path, sizeof path, "%s/work/Far.url", utf); none &= nothing(path);
    check("nor is a file that leads there", none); snprintf(path, sizeof path, "%s/work/Near.url", utf); check("an ordinary link has a picture", picture(path, 48) != 0);
    check("what is not there has none", nothing("C:/none/at.exe") && nothing("") && nothing("shell:AppsFolder\\No.Such_App!App") &&
        nothing("::{20D04FE0-3AEA-1069-A2D8-08002B30309D}") && nothing("shell:Personal") && nothing("https://example.com/a.exe"));
    check("too little room is refused", vein_app_picture(T("C:/Windows/explorer.exe"), 64, dots, 64 * 64 * 4 - 1) == 0 && vein_app_picture(NULL, 5, 64, dots, sizeof dots) == 0);
    const char *turn[3] = { "C:/Windows/explorer.exe", "C:/Windows/win.ini", count ? targets[0] : "C:/Windows/regedit.exe" };
    for (int i = 0; i < 60; i++) picture(turn[i % 3], 64);
    DWORD handles, later, gdi = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS), user = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS); GetProcessHandleCount(GetCurrentProcess(), &handles);
    double began = now(); int got = 0; for (int i = 0; i < 2000; i++) got += picture(turn[i % 3], 64) != 0;
    double took = now() - began; DWORD gdi2 = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS), user2 = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
        GetProcessHandleCount(GetCurrentProcess(), &later);
    printf("--   2,000 calls: %d pictures, %.2f ms each, GDI %lu to %lu, USER %lu to %lu, handles %lu to %lu\n", got, took / 2000, gdi, gdi2, user, user2, handles, later);
    check("2,000 pictures leave nothing behind", got == 2000 && gdi2 <= gdi + 2 && user2 <= user + 2 && later <= handles + 20);
}

static void emoji(void) {
    static const char *const faces[] = { "\xf0\x9f\x98\x80", "\xe2\x9d\xa4\xef\xb8\x8f", "\xf0\x9f\x91\xa8\xe2\x80\x8d\xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x91\xa7", "\xf0\x9f\x87\xb2\xf0\x9f\x87\xbb",
        "\xf0\x9f\x91\x8d\xf0\x9f\x8f\xbd", "1\xef\xb8\x8f\xe2\x83\xa3", "\xf0\x9f\x96\xa4", "\xe2\x9d\xa4", "\xf0\x9f\x8f\xb3\xef\xb8\x8f\xe2\x80\x8d\xf0\x9f\x8c\x88", "\xe2\x9e\x96", "\xe2\x98\x9d\xf0\x9f\x8f\xbf" };
    char target[200], name[40]; int drawn_all = 1, middle = 1;
    CreateDirectoryW(L"icons", NULL);
    for (int i = 0; i < (int)ARRAYSIZE(faces); i++) for (uint32_t side = 16; side <= 256; side *= 2) {
        snprintf(target, sizeof target, "emoji:%s", faces[i]); memset(dots, 0x77, sizeof dots); double began = now(); uint64_t got = picture(target, side); double took = now() - began;
        uint32_t l = side, t = side, r = 0, b = 0;
        for (uint32_t y = 0; got && y < side; y++) for (uint32_t x = 0; x < side; x++) if (dots[(y * side + x) * 4 + 3] > 8) { if (x < l) l = x; if (y < t) t = y; if (x > r) r = x; if (y > b) b = y; }
        printf("--   emoji %d at %u: %s, dots from %u,%u to %u,%u, %.1f ms\n", i, side, got ? "drawn" : "none", l, t, r, b, took);
        // The font of Windows has no flags of countries, and plain letters are not given for one.
        if (i == 3) drawn_all &= got == 0; else { drawn_all &= got == ((uint64_t)side << 32 | side); middle &= abs((int)(l + r) - (int)side + 1) <= 3 && abs((int)(t + b) - (int)side + 1) <= 3 && (r - l > side * 3 / 4 || b - t > side * 3 / 4); }
        snprintf(name, sizeof name, "emoji%02d", i); if (got) save(name, side, side);
    }
    check("emoji are drawn in every size, and no letters for a flag", drawn_all); check("in the middle, and large", middle);
    check("what is no emoji has no picture", nothing("emoji:") && nothing("emoji:a") && nothing("emoji:5") && nothing("emoji:hello") && nothing("emoji:\xff\xfe") && nothing("emoji: ") && nothing("emoji:\xe2\x80\x8d") && nothing("emoji:\xef\xb8\x8f")
        && nothing("emoji:\xe4\xbd\xa0") && nothing("emoji:\xf0\x9f\x98\x80\xf0\x9f\x98\x80") && nothing("emoji:\xf0\x9f\x98\x80" "a") && nothing("emoji:\xf3\xb0\x80\x80"));
    memset(target, 'x', sizeof target); memcpy(target, "emoji:", 6); check("nor what is too long, or has too little room", vein_app_picture((const uint8_t *)target, 6 + 65, 64, dots, sizeof dots) == 0 && vein_app_picture(T("emoji:\xf0\x9f\x98\x80"), 64, dots, 64 * 64 * 4 - 1) == 0);
    for (int i = 0; i < 100; i++) { snprintf(target, sizeof target, "emoji:%s", faces[i % 3]); picture(target, 64); }
    // Memory wanders by some 5 MB as Windows gives it back when it likes: in 40,000 emoji it began at 34 MB, stayed between 31 and 37, and ended at 35. So the
    // average of the later rounds is compared with that of the earlier ones. One picture forgotten for each emoji would be over 50 MB here. The font
    // cache may grow in the first round, which does not count. EMOJI_ROUNDS and EMOJI_EACH make it longer.
    const char *more = getenv("EMOJI_ROUNDS"), *many = getenv("EMOJI_EACH"); int rounds = more ? atoi(more) : 13, each = many ? atoi(many) : 500, clean = 1;
    double early = 0, late = 0; int early_n = 0, late_n = 0; PROCESS_MEMORY_COUNTERS_EX m = { 0 };
    for (int round = 0; round < rounds; round++) {
        DWORD handles, later, gdi = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS), user = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS); int got = 0;
        GetProcessHandleCount(GetCurrentProcess(), &handles); double began = now();
        for (int i = 0; i < each; i++) { snprintf(target, sizeof target, "emoji:%s", faces[i % 3]); got += picture(target, 64) != 0; }
        double took = now() - began; GetProcessHandleCount(GetCurrentProcess(), &later); GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&m, sizeof m);
        DWORD gdi2 = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS), user2 = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
        printf("--   %d emoji: %d drawn, %.2f ms each, GDI %lu to %lu, USER %lu to %lu, handles %lu to %lu, memory %llu KB\n",
            each, got, took / each, gdi, gdi2, user, user2, handles, later, (unsigned long long)m.PrivateUsage / 1024);
        clean &= got == each && gdi2 <= gdi + 2 && user2 <= user + 2 && later <= handles + 20;
        if (round > rounds / 2) { late += (double)m.PrivateUsage; late_n++; } else if (round > 0) { early += (double)m.PrivateUsage; early_n++; }
    }
    early /= early_n ? early_n : 1; late /= late_n ? late_n : 1;
    printf("--   memory on average: %.0f KB in the first half, %.0f KB in the second\n", early / 1024, late / 1024);
    check("thousands of emoji leave nothing behind", clean && early_n && late_n && late < early + 4 * (1 << 20));
}

// Draws something into `dots`, on the grey of a taskbar.
static void drawn(const char *name, int w, int h, HICON icon, HWND window) {
    BITMAPINFO form = { .bmiHeader = { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB, 0, 0, 0, 0, 0 } }; void *bits = NULL;
    HDC dc = CreateCompatibleDC(NULL); HBITMAP map = CreateDIBSection(dc, &form, DIB_RGB_COLORS, &bits, NULL, 0); HGDIOBJ old = SelectObject(dc, map);
    RECT all = { 0, 0, w, h }; HBRUSH grey = CreateSolidBrush(RGB(60, 60, 60)); FillRect(dc, &all, grey);
    if (icon) DrawIconEx(dc, 0, 0, icon, w, h, 0, NULL, DI_NORMAL); else PrintWindow(window, dc, 2);
    GdiFlush(); size_t n = (size_t)w * (size_t)h;
    if (n * 4 <= sizeof dots) { for (size_t i = 0; i < n; i++) { uint8_t *p = (uint8_t *)bits + i * 4; dots[i * 4] = p[2]; dots[i * 4 + 1] = p[1]; dots[i * 4 + 2] = p[0]; dots[i * 4 + 3] = 255; }
        save(name, (uint32_t)w, (uint32_t)h); }
    else { char path[100]; snprintf(path, sizeof path, "icons/%s-%dx%d.bgra", name, w, h); FILE *f = fopen(path, "wb"); if (f) { fwrite(bits, 4, n, f); fclose(f); } }
    SelectObject(dc, old); DeleteObject(map); DeleteDC(dc); DeleteObject(grey);
}
static void icons(void) {
    CreateDirectoryW(L"icons", NULL); int right = 1; const int sides[] = { 16, 20, 24, 28, 32, 40, 48, 64, 96 };
    for (size_t i = 0; i < ARRAYSIZE(sides); i++) {
        HICON one = vein_own_icon(sides[i]); ICONINFO in = { 0 }; BITMAP is = { 0 };
        right &= one && GetIconInfo(one, &in) && GetObjectW(in.hbmColor, sizeof is, &is) && is.bmWidth == sides[i];
        if (one) drawn("own", sides[i], sides[i], one, NULL);
        if (in.hbmColor) DeleteObject(in.hbmColor);
        if (in.hbmMask) DeleteObject(in.hbmMask);
        if (one) DestroyIcon(one);
    }
    check("Vein's icon is made in every size asked for", right);
    DWORD before = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS); for (int i = 0; i < 500; i++) DestroyIcon(vein_own_icon(24));
    check("and given back", GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS) <= before + 1);
    // Windows of the same kind as Blood's, one before and one after.
    WNDCLASSW kind = { .lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"BloodUiWindowClass" }; RegisterClassW(&kind);
    HWND panel = CreateWindowExW(0, kind.lpszClassName, L"Vein", WS_POPUP, 0, 0, 10, 10, NULL, NULL, kind.hInstance, NULL); vein_wear_icon();
    HWND later = CreateWindowExW(0, kind.lpszClassName, L"Vein Settings", WS_POPUP, 0, 0, 10, 10, NULL, NULL, kind.hInstance, NULL);
    check("all windows of Vein wear it", panel && later && GetClassLongPtrW(later, GCLP_HICON) && GetClassLongPtrW(later, GCLP_HICONSM)); DestroyWindow(later); DestroyWindow(panel);
}

// What a drag carries, without dragging.
static UINT files_in(IDataObject *given) {
    FORMATETC form = { CF_HDROP, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL }; STGMEDIUM got; UINT n = 0;
    if (given && SUCCEEDED(IDataObject_GetData(given, &form, &got))) { n = DragQueryFileW((HDROP)got.hGlobal, 0xFFFFFFFF, NULL, 0); ReleaseStgMedium(&got); }
    return n;
}
static int text_in(IDataObject *given, WCHAR *out, size_t room) {
    FORMATETC form = { CF_UNICODETEXT, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL }; STGMEDIUM got; out[0] = 0;
    if (given && SUCCEEDED(IDataObject_GetData(given, &form, &got))) { const WCHAR *s = GlobalLock(got.hGlobal); if (s) lstrcpynW(out, s, (int)room); GlobalUnlock(got.hGlobal);
        ReleaseStgMedium(&got); }
    return out[0] != 0;
}
static void carried(void) {
    WCHAR said[100]; OleInitialize(NULL);
    IDataObject *two = vein_drag_data(1, T("C:/Windows/win.ini\nC:\\Windows\\System32\\drivers\\etc\\hosts\nC:/none.txt\n")),
        *none = vein_drag_data(1, T("C:/none.txt")), *words = vein_drag_data(2, T("Gr\xc3\xbc\xc3\x9f" "e \xf0\x9f\x98\x80\nzwei"));
    FORMATETC list = { (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_SHELLIDLIST), NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    check("files of two folders are carried, without the one that is gone", files_in(two) == 2 && IDataObject_QueryGetData(two, &list) == S_OK);
    check("no file is no drag", none == NULL && vein_drag_data(3, T("x")) == NULL && vein_drag_data(2, NULL, 0) == NULL);
    check("a text is carried whole", text_in(words, said, 100) && !wcscmp(said, L"Gr\u00fc\u00dfe \xD83D\xDE00\nzwei"));
    check("without the button nothing begins", vein_drag_out(2, T("x")) == 0);
    if (two) IDataObject_Release(two);
    if (words) IDataObject_Release(words);
    OleUninitialize();
}

#include "windows-probe-parts-desk.h"

static int speech(const char *file, const char *language) {
    char line[1100]; snprintf(line, sizeof line, "VEIN_SPEECH_FILE=%s", file); _putenv(line);
    static uint8_t out[100000]; double began = now(); int32_t how = vein_dictate(1, T(language));
    printf("--   begins: %d after %.0f ms\n", how, now() - began); if (how != 1) return 1;
    uint64_t n; int guesses = 0;
    do { Sleep(20); while (vein_next()) guesses++; n = vein_spoken_words(out, sizeof out - 1); out[n] = 0; } while (!strncmp((char *)out, "on\n", 3) && now() - began < 100000);
    printf("--   %.0f ms, told %d times\n%s\n", now() - began, guesses, out);
    return strncmp((char *)out, "done\n", 5) != 0;
}
static void speech_rules(const char *file) {
    uint8_t out[400]; char line[1100];
    _putenv("VEIN_PASTEBOARD=vein.test"); check("a test never opens the microphone", vein_dictate(1, T("en-US")) == 0 &&
        vein_spoken_words(out, 400) == 0 && vein_expand_watch(T("btw"), 0) == 0 && vein_ask_secret(T("a"), T("b"), out, 400) == UINT64_MAX - 1); _putenv("VEIN_PASTEBOARD=");
    snprintf(line, sizeof line, "VEIN_SPEECH_FILE=%s", file); _putenv(line);
    check("a language that is not here is told so", vein_dictate(1, T("ja-JP")) == -3 && vein_dictate(1, T("en-GB")) == -3 &&
        vein_dictate(1, T("nonsense!")) == -3 && vein_dictate(1, T("\xff")) == -3);
    check("ending without a beginning does nothing", vein_dictate(0, NULL, 0) == 0 && vein_dictate(2, NULL, 0) == 1);
    check("a language without a country begins", vein_dictate(1, T("en")) == 1); check("a second beginning is refused", vein_dictate(1, T("en")) == 0);
    Sleep(1500); double began = now(); check("throwing away leaves no words", vein_dictate(2, NULL, 0) == 1 && vein_spoken_words(out, 400) == 0);
    check("and the next one can begin right away", vein_dictate(1, NULL, 0) == 1); printf("--   thrown away and begun again in %.0f ms\n", now() - began); Sleep(150);
    began = now(); vein_dictate(0, NULL, 0); while (vein_spoken_words(out, 400) >= 3 && !memcmp(out, "on\n", 3) && now() - began < 15000) Sleep(10);
    printf("--   ended after %.0f ms\n", now() - began); check("ending early keeps the words so far", !memcmp(out, "done\n", 5) && vein_spoken_words(out, 400) > 5);
    _putenv("VEIN_SPEECH_FILE=C:/none.wav"); check("a sound that cannot be opened is told", vein_dictate(1, T("en-US")) == 0);
}

int main(int count, char **words) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (count > 2 && !strcmp(words[1], "speech")) { if (count > 3) return speech(words[2], words[3]); speech_rules(words[2]); return bad; }
    if (count > 1 && !strcmp(words[1], "field")) return field();
    if (count > 1 && !strcmp(words[1], "desk")) { desk(); return bad; }
    // Without a key or a click: the question for a password, dark and light, as pictures.
    if (count > 1 && !strcmp(words[1], "look")) { CreateDirectoryW(L"icons", NULL); g_only_looks = 1; looks_like(0, "ask-dark"); looks_like(1, "ask-light"); return bad; }
    if (count > 2 && !strcmp(words[1], "page")) { page(words[2]); return bad; }
    if (count > 1 && !strcmp(words[1], "emoji")) { emoji(); return bad; }
    logic(); emoji(); layouts(); icons(); carried(); pictures(count > 2 ? count - 2 : 0, words + 2);
    return bad;
}
