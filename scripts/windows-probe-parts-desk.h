// The checks of windows-probe-parts.c that need a desktop. Every press and click is held back unless a window of this program is under it.
#pragma once

static HWND g_other, g_plain, g_hidden;
static DWORD g_other_pid;

// The other program: a field, a field for a password, and a place that takes what is dropped and shows it in its title.
static HRESULT STDMETHODCALLTYPE drop_ask(IDropTarget *t, REFIID id, void **out) { if (IsEqualIID(id, &IID_IUnknown) || IsEqualIID(id, &IID_IDropTarget)) { *out = t; return S_OK; } *out = NULL;
    return E_NOINTERFACE; }
static ULONG STDMETHODCALLTYPE drop_ref(IDropTarget *t) { (void)t; return 1; }
static HRESULT STDMETHODCALLTYPE drop_enter(IDropTarget *t, IDataObject *d, DWORD k, POINTL p, DWORD *how) { (void)t; (void)d; (void)k; (void)p; *how &= DROPEFFECT_COPY; return S_OK; }
static HRESULT STDMETHODCALLTYPE drop_over(IDropTarget *t, DWORD k, POINTL p, DWORD *how) { (void)t; (void)k; (void)p; *how &= DROPEFFECT_COPY; return S_OK; }
static HRESULT STDMETHODCALLTYPE drop_leave(IDropTarget *t) { (void)t; return S_OK; }
static HRESULT STDMETHODCALLTYPE drop_take(IDropTarget *t, IDataObject *d, DWORD k, POINTL p, DWORD *how) {
    (void)t; (void)k; (void)p; WCHAR said[100], title[140]; DWORD may = *how;
    if (text_in(d, said, 100)) _snwprintf(title, 140, L"text %ls", said); else _snwprintf(title, 140, L"files %u may %lu", files_in(d), may);
    SetWindowTextW(g_other, title); *how = DROPEFFECT_COPY; return S_OK;
}
static IDropTargetVtbl drop_table = { drop_ask, drop_ref, drop_ref, drop_enter, drop_over, drop_leave, drop_take };
static IDropTarget drop = { &drop_table };

static LRESULT CALLBACK field_proc(HWND w, UINT m, WPARAM a, LPARAM b) { if (m == WM_DESTROY) { PostQuitMessage(0); return 0; } if (m == WM_APP) { SetFocus(GetDlgItem(w, (int)a)); return 0; }
    return DefWindowProcW(w, m, a, b); }
static int field(void) {
    OleInitialize(NULL);
    WNDCLASSW c = { .lpfnWndProc = field_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"VeinProbeField", .hbrBackground = (HBRUSH)(COLOR_WINDOW + 1) }; RegisterClassW(&c);
    g_other = CreateWindowExW(WS_EX_TOPMOST, c.lpszClassName, L"Vein probe", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 500, 100, 400, 300, NULL, NULL, c.hInstance, NULL);
    CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL, 10, 10, 300, 30, g_other, (HMENU)1, c.hInstance, NULL);
    CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_PASSWORD, 10, 50, 300, 30, g_other, (HMENU)2, c.hInstance, NULL);
    RegisterDragDrop(g_other, &drop); UINT_PTR end = SetTimer(NULL, 0, 60000, NULL);
    for (MSG m; GetMessageW(&m, NULL, 0, 0) > 0 && !(m.message == WM_TIMER && !m.hwnd && m.wParam == end);) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}

static int ready(void) { return GetForegroundWindow() == g_other; }
static int press(WORD vk, int shift) {
    if (!ready()) { printf("--   another window is in front, nothing is typed\n"); return 0; }
    INPUT in[4] = { 0 }; int n = 0; for (int i = 0; i < 4; i++) { in[i].type = INPUT_KEYBOARD; }
#define KEY(code, up) (in[n].ki.wVk = (code), in[n].ki.wScan = (WORD)MapVirtualKeyW((code), MAPVK_VK_TO_VSC), in[n].ki.dwFlags = ((up) ? KEYEVENTF_KEYUP : 0) | ((code) == VK_LEFT ? KEYEVENTF_EXTENDEDKEY : 0), n++)
    if (shift) KEY(VK_SHIFT, 0);
    KEY(vk, 0); KEY(vk, 1);
    if (shift) KEY(VK_SHIFT, 1);
    SendInput((UINT)n, in, sizeof *in); Sleep(8); return 1;
}
static void type(const char *s) { for (; *s; s++) if (!press(*s == ';' ? VK_OEM_1 : *s == ' ' ? VK_SPACE : *s == '<' ? VK_LEFT : *s == '-' ? VK_BACK : (WORD)(*s & ~32),
    *s >= 'A' && *s <= 'Z')) return; }
static void clear(void) { press(VK_LEFT, 0); SendMessageW(g_plain, WM_SETTEXT, 0, (LPARAM)L""); vein_expand_found((uint8_t[200]){ 0 }, 200); while (vein_next()) {} }
static int holds(const WCHAR *words) { WCHAR now_there[100] = L""; Sleep(40); SendMessageW(g_plain, WM_GETTEXT, 100, (LPARAM)now_there);
    if (wcscmp(now_there, words)) printf("--   the field holds \"%ls\"\n", now_there); return !wcscmp(now_there, words); }
// Whether this keyword was found and told, once.
static int heard(const char *word) {
    char got[200] = ""; int told = 0; double began = now();
    while (now() - began < (word ? 1500 : 250) && !told) { for (uint32_t e; (e = vein_next()) != 0;) told |= e == EV_EXPAND; Sleep(1); }
    double took = now() - began; uint64_t n = vein_expand_found((uint8_t *)got, sizeof got - 1); got[n < sizeof got ? n : 0] = 0;
    if (word && told) printf("--   told %.0f ms after the last press\n", took);
    return word ? told && !strcmp(got, word) && vein_expand_found((uint8_t *)got, sizeof got) == 0 : !told && n == 0;
}
static void turn_to(int id) { SendMessageW(g_other, WM_APP, (WPARAM)id, 0); Sleep(60); }
static void mouse(DWORD what) { INPUT in = { .type = INPUT_MOUSE, .mi.dwFlags = what }; SendInput(1, &in, sizeof in); }
static int over(HWND w, int x, int y) {
    POINT p = { x, y }; ClientToScreen(w, &p); SetCursorPos(p.x, p.y); mouse(MOUSEEVENTF_MOVE); Sleep(30);
    POINT at; GetCursorPos(&at); HWND under = WindowFromPoint(at); int own = under && GetAncestor(under, GA_ROOT) == GetAncestor(w, GA_ROOT);
        if (!own) printf("--   another window is under the pointer, nothing is clicked\n"); return own;
}

static double presses(int count) { double began = now(); for (int i = 0; i < count && ready(); i++) { INPUT in = { .type = INPUT_KEYBOARD, .ki.wVk = VK_F24 }; SendInput(1, &in, sizeof in);
    in.ki.dwFlags = KEYEVENTF_KEYUP; SendInput(1, &in, sizeof in); } return (now() - began) * 1000 / count; }
static void keywords(void) {
    double without = presses(500); check("watching begins", vein_expand_watch(T("btw\n;sig\nLOL"), 0) == 1); Sleep(100); double with = presses(500);
    printf("--   a press down and up: %.0f us, %.0f us while watching\n", without, with); clear();
    type("btw"); check("a keyword is heard", heard("btw")); check("and taken back", vein_erase(3) == 1 && holds(L"")); check("only once", vein_erase(3) == 0);
    clear(); type("oh ;sig"); check("one that begins with a sign", heard(";sig") && vein_erase(4) == 1 && holds(L"oh "));
    clear(); type("LOL"); check("with Shift", heard("LOL")); clear(); type("lol xbtw"); check("neither other letters nor the end of a word", heard(NULL));
    clear(); type("btx-w"); check("backspace is understood", heard("btw"));
    clear(); type("bt<w"); check("an arrow makes it forget", heard(NULL));
    clear(); type("bt"); if (over(g_plain, 200, 10)) { mouse(MOUSEEVENTF_LEFTDOWN); mouse(MOUSEEVENTF_LEFTUP); Sleep(60); } type("w"); check("a click makes it forget", holds(L"btw") && heard(NULL));
    clear(); type("bt"); turn_to(2); turn_to(1); type(" bt"); turn_to(2); type("w"); check("another field makes it forget", heard(NULL));
    turn_to(2); type("btw"); check("nothing in a password field", heard(NULL)); turn_to(1);
    clear(); type("btw"); Sleep(150); type("x"); check("what is typed after it holds it back", vein_expand_found((uint8_t[99]){ 0 }, 99) == 0 && vein_erase(3) == 0);
    clear(); type("btw"); int got = heard("btw"); type("y"); check("also between hearing and taking back", got && vein_erase(3) == 0 && holds(L"btwy"));
    clear(); type("btw"); Sleep(2200); check("after two seconds it is too old", vein_expand_found((uint8_t[99]){ 0 }, 99) == 0);
    clear(); type("bt"); Sleep(10300); type("w"); check("so are letters after ten quiet seconds", holds(L"btw") && heard(NULL));
    HWND own = CreateWindowExW(WS_EX_TOPMOST, L"EDIT", L"", WS_POPUP | WS_VISIBLE, 100, 450, 200, 30, NULL, NULL, NULL, NULL), theirs = g_other; SetForegroundWindow(own); SetFocus(own); pump(100);
    g_other = own; type("btw"); pump(100); WCHAR in_own[20] = L""; GetWindowTextW(own, in_own, 20); check("what is typed into Vein itself is left out", !wcscmp(in_own, L"btw") && heard(NULL));
    g_other = theirs; SetForegroundWindow(theirs); DestroyWindow(own); Sleep(200); turn_to(1);
    clear(); check("other words take their place at once", vein_expand_watch(T("new"), 0) == 1); type("btw new"); check("and are heard", heard("new"));
    double began = now(); check("watching ends", vein_expand_watch(NULL, 0, 0) == 1); printf("--   it ended in %.0f ms\n", now() - began); clear(); type("new");
        check("and nothing is heard then", heard(NULL));
    check("it begins again", vein_expand_watch(T("btw"), 0) == 1); clear(); type("btw"); check("and hears", heard("btw")); vein_expand_watch(NULL, 0, 0);
}

static volatile LONG g_ups, g_far, g_begin; static int32_t g_dragged; static uint32_t g_kind; static const char *g_what;
static LRESULT CALLBACK from_proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    // The same as Blood's window does.
    if (m == WM_LBUTTONDOWN) { SetCapture(w); g_begin = 1; return 0; }
    if (m == WM_LBUTTONUP) { g_ups++; g_far = (short)LOWORD(b) == -9999; if (GetCapture() == w) ReleaseCapture(); return 0; }
    return DefWindowProcW(w, m, a, b);
}
static DWORD WINAPI hand(LPVOID with) {
    HWND from = with; if (!over(from, 50, 50)) return 0;
    mouse(MOUSEEVENTF_LEFTDOWN); Sleep(150);
    if (g_what[0] == '!') { INPUT in = { .type = INPUT_KEYBOARD, .ki.wVk = VK_ESCAPE }; SendInput(1, &in, sizeof in); in.ki.dwFlags = KEYEVENTF_KEYUP; SendInput(1, &in, sizeof in); Sleep(150); }
    else for (int i = 1; i <= 8; i++) { over(g_other, 200 + i, 150 + i); }
    mouse(MOUSEEVENTF_LEFTUP); return 0;
}
static int dragged(HWND from, uint32_t kind, const char *what, const WCHAR *title) {
    WCHAR said[140] = L""; g_ups = g_far = g_begin = 0; g_dragged = -9; g_kind = kind; g_what = what; SetWindowTextW(g_other, L"nothing");
    HANDLE t = CreateThread(NULL, 0, hand, from, 0, NULL);
    for (int i = 0; i < 1500; i++) { pump(2); if (g_begin) { g_begin = 0; g_dragged = vein_drag_out(kind, T(what)); pump(100); break; } }
    WaitForSingleObject(t, 5000); CloseHandle(t); pump(200); GetWindowTextW(g_other, said, 140);
    if (wcscmp(said, title)) printf("--   the other program says \"%ls\"\n", said);
    return g_dragged == 1 && g_ups == 1 + (what[0] == '!') && !wcscmp(said, title);
}
static void drags(void) {
    WNDCLASSW c = { .lpfnWndProc = from_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"VeinProbeFrom", .hbrBackground = (HBRUSH)(COLOR_WINDOW + 1) }; RegisterClassW(&c);
    HWND from = CreateWindowExW(WS_EX_TOPMOST, c.lpszClassName, L"From", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 300, 300, NULL, NULL, c.hInstance, NULL); pump(300);
    OleInitialize(NULL);
    check("two files are dropped, only as copies, and the button is told", dragged(from, 1, "C:/Windows/win.ini\nC:/Windows/System32/notepad.exe", L"files 2 may 1") && g_far);
    check("a text is dropped", dragged(from, 2, "Hello out there", L"text Hello out there"));
    check("Escape drops nothing", dragged(from, 2, "!", L"nothing"));
    DWORD gdi = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS); dragged(from, 1, "C:/Windows/win.ini", L"files 1 may 1");
        printf("--   GDI objects around one more drag: %lu to %lu\n", gdi, GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS));
    OleUninitialize(); DestroyWindow(from);
}

static uint8_t g_word[300]; static uint64_t g_length;
static DWORD WINAPI asking(LPVOID with) { (void)with; memset(g_word, 0, sizeof g_word); g_length = vein_ask_secret(T("Probe"),
    T("The password for the machine \xe2\x80\x9c" "attic\xe2\x80\x9d. It is used once & not kept.\nA second line."), g_word, sizeof g_word); return 0; }
static HWND question(void) { for (int i = 0; i < 200; i++) { HWND w = FindWindowW(L"VeinSecretClass", L"Probe"); if (w && IsWindowVisible(w)) return w; pump(10); } return NULL; }
static int g_fronts, g_only_looks;
static int answered(const WCHAR *letters, WPARAM key, const char *name) {
    // Vein is in front when it asks. Whoever pressed the last key may come to the front, which is this program then.
    if (!g_only_looks) { keybd_event(VK_F24, 0, 0, 0); keybd_event(VK_F24, 0, KEYEVENTF_KEYUP, 0); }
    HANDLE t = CreateThread(NULL, 0, asking, NULL, 0, NULL); HWND w = question(), edit = w ? GetDlgItem(w, 100) : NULL; pump(300);
    if (!edit) { CloseHandle(t); return 0; }
    g_fronts += GetForegroundWindow() == w && (GetWindowLongPtrW(edit, GWL_STYLE) & ES_PASSWORD) != 0;
    // Straight to the field, so nothing passes over the keyboard.
    for (const WCHAR *p = letters; *p; p++) PostMessageW(edit, WM_CHAR, *p, 1);
    pump(150); RECT r; GetClientRect(w, &r); GetWindowRect(w, &r); if (name) drawn(name, r.right - r.left, r.bottom - r.top, NULL, w);
    PostMessageW(edit, WM_KEYDOWN, key, 1); int ended = 0; for (int i = 0; i < 200 && !ended; i++) { pump(10); ended = WaitForSingleObject(t, 0) == WAIT_OBJECT_0; }
    CloseHandle(t); return ended;
}
static void looks_like(DWORD light, const char *name) {
    HKEY mine, inside; const WCHAR *place = L"Software\\VeinProbeParts";
    if (RegCreateKeyExW(HKEY_CURRENT_USER, place, 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, NULL, &mine, NULL) != ERROR_SUCCESS) return;
    RegCreateKeyExW(mine, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, NULL, &inside, NULL);
        RegSetValueExW(inside, L"AppsUseLightTheme", 0, REG_DWORD, (BYTE *)&light, 4); RegCloseKey(inside);
    // Only this program believes it.
    if (RegOverridePredefKey(HKEY_CURRENT_USER, mine) == ERROR_SUCCESS) { check("Escape gives nothing", answered(L"abc", VK_ESCAPE, name) && g_length == 0 && g_word[0] == 0);
        RegOverridePredefKey(HKEY_CURRENT_USER, NULL); }
    RegCloseKey(mine); RegDeleteTreeW(HKEY_CURRENT_USER, place);
}

static void tray(void) {
    vein_start(); pump(300); HWND w = NULL; for (HWND e = NULL; (e = FindWindowExW(NULL, e, L"VeinTrayClass", NULL)) != NULL;) { DWORD pid = 0; GetWindowThreadProcessId(e, &pid);
        if (pid == GetCurrentProcessId()) w = e; }
    NOTIFYICONIDENTIFIER one = { .cbSize = sizeof one, .hWnd = w, .uID = 1 }; RECT r = { 0 }; HRESULT there = Shell_NotifyIconGetRect(&one, &r);
    printf("--   icon at %ld,%ld, %ldx%ld, made %d dots wide\n", r.left, r.top, r.right - r.left, r.bottom - r.top, vein_tray_side()); check("the icon stands beside the clock", w && there == S_OK);
    // Only the place of this icon, to look at.
    if (there == S_OK) { HDC screen = GetDC(NULL), dc = CreateCompatibleDC(screen); int wide = r.right - r.left, high = r.bottom - r.top;
        BITMAPINFO form = { .bmiHeader = { sizeof(BITMAPINFOHEADER), wide, -high, 1, 32, BI_RGB, 0, 0, 0, 0, 0 } }; void *bits;
        HBITMAP map = CreateDIBSection(dc, &form, DIB_RGB_COLORS, &bits, NULL, 0); HGDIOBJ old = SelectObject(dc, map);
        BitBlt(dc, 0, 0, wide, high, screen, r.left, r.top, SRCCOPY); GdiFlush(); char path[60]; snprintf(path, sizeof path, "icons/tray-%dx%d.bgra", wide, high); FILE *f = fopen(path, "wb");
        if (f) { fwrite(bits, 4, (size_t)wide * (size_t)high, f); fclose(f); } SelectObject(dc, old); DeleteObject(map); DeleteDC(dc); ReleaseDC(NULL, screen); }
    DWORD before = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS); for (int i = 0; i < 20; i++) { vein_show_icon(0); vein_show_icon(1); }
        SendMessageW(w, RegisterWindowMessageW(L"TaskbarCreated"), 0, 0); SendMessageW(w, WM_DISPLAYCHANGE, 0, 0);
    check("shown and hidden twenty times it leaves nothing behind", GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS) <= before + 2 && Shell_NotifyIconGetRect(&one, &r) == S_OK);
    vein_show_icon(0); pump(200); check("hidden it is gone", Shell_NotifyIconGetRect(&one, &r) != S_OK);
}

static void desk(void) {
    CreateDirectoryW(L"icons", NULL); WCHAR own[1000], line[1100]; GetModuleFileNameW(NULL, own, 1000); _snwprintf(line, 1100, L"\"%ls\" field", own);
    STARTUPINFOW si = { .cb = sizeof si }; PROCESS_INFORMATION pi; POINT before; GetCursorPos(&before);
    if (!CreateProcessW(NULL, line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) { check("the other program started", 0); return; }
    for (int i = 0; i < 100 && !(g_other = FindWindowW(L"VeinProbeField", NULL)); i++) Sleep(50);
    GetWindowThreadProcessId(g_other, &g_other_pid); pump(300); g_plain = GetDlgItem(g_other, 1); g_hidden = GetDlgItem(g_other, 2);
    tray(); looks_like(0, "ask-dark"); looks_like(1, "ask-light");
    check("Return gives the password", answered(L"p\u00e4ss w\u00f6rd", VK_RETURN, NULL) && g_length == 11 && !strcmp((char *)g_word, "p\xc3\xa4ss w\xc3\xb6rd"));
        check("nothing typed is nothing", answered(L"", VK_RETURN, NULL) && g_length == 0);
    check("each time it came to the front and showed dots", g_fronts == 4);
    keybd_event(VK_F24, 0, 0, 0); keybd_event(VK_F24, 0, KEYEVENTF_KEYUP, 0); SetForegroundWindow(g_other); Sleep(300);
    if (g_other_pid == pi.dwProcessId && ready()) { turn_to(1); keywords(); drags(); } else check("the test window is in front", 0);
    SetCursorPos(before.x, before.y); PostMessageW(g_other, WM_CLOSE, 0, 0); if (WaitForSingleObject(pi.hProcess, 3000) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 0);
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
}

// A browser with a profile of its own shows a page with a password and a field. By hand: `windows-probe-parts.exe page C:\\path\\msedge.exe`
static void page(const char *browser) {
    WCHAR here[900], line[3000], program[1000] = L""; char utf[1000]; MultiByteToWideChar(CP_UTF8, 0, browser, -1, program, 1000); GetCurrentDirectoryW(900, here); vein_to_utf8(here, utf, sizeof utf);
    put(L"page.html", "<title>VeinProbePage</title><body style='background:#ddd'><input type=password autofocus><p><input id=b>");
    _snwprintf(line, 3000,
        L"\"%ls\" --user-data-dir=\"%ls\\browser\" --no-first-run --no-default-browser-check --disable-sync"
        L" --disable-background-networking --disable-component-update --window-size=500,300 --app=\"file:///%ls/page.html\"", program, here, here);
    STARTUPINFOW si = { .cb = sizeof si }; PROCESS_INFORMATION pi; if (!CreateProcessW(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { check("the browser started", 0); return; }
    g_other = NULL; for (int i = 0; i < 300 && !g_other; i++) { Sleep(50); g_other = FindWindowW(L"Chrome_WidgetWin_1", L"VeinProbePage"); }
    keybd_event(VK_F24, 0, 0, 0); keybd_event(VK_F24, 0, KEYEVENTF_KEYUP, 0); if (g_other) SetForegroundWindow(g_other);
    Sleep(2500); vein_expand_watch(T("btw\n;sig"), 0); Sleep(100);
    if (g_other && ready()) {
        // The first question of all, which the browser is not ready for.
        type("btw"); Sleep(1500); check("nothing in the password field of a page, asked for the first time", vein_expand_found((uint8_t[99]){ 0 }, 99) == 0); while (vein_next()) {}
        type(";sig"); check("nor the second time", heard(NULL)); press(VK_TAB, 0); Sleep(200);
        type("btw"); check("the field of a page is not one", heard("btw") && vein_erase(3) == 1); type(" ;sig"); check("and answers the second time too", heard(";sig"));
    } else check("the page is in front", 0);
    vein_expand_watch(NULL, 0, 0); if (g_other) PostMessageW(g_other, WM_CLOSE, 0, 0); WaitForSingleObject(pi.hProcess, 5000); CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
}
