// Asks for a password in a window of its own, which shows dots.
#include "vein_win.h"
#include "../test_store.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <stdlib.h>
#include <string.h>

// 2 asks whether Vein is quitting.
uint32_t vein_media_stop(uint32_t how);

enum { LETTERS = 1024, WIDE = 380, EDGE = 20, LINE = 30, FIELD = 23, GAP = 14, BUTTON = 96, FIELD_ID = 100, WORDS_ID = 101, LONGEST_WAIT = 10 * 60 * 1000, QUITS = 2, TOO_LONG = WM_APP + 1 };
// Nobody answered: cancelled, too late, or another question is still open.
#define NO_ANSWER (UINT64_MAX - 1)

typedef struct {
    WCHAR *title, *words;
    HWND field, says, yes, no;
    HFONT font;
    HBRUSH back, inside;
    COLORREF ink;
    int dark, made, given;
    uint8_t *out;
    uint64_t room, length;
} Ask;

static int at(int size, UINT dpi) { return MulDiv(size, (int)dpi, 96); }

static int height_of(Ask *a, HWND w, UINT dpi) {
    RECT box = { 0, 0, at(WIDE - 2 * EDGE, dpi), 0 };
    HDC dc = GetDC(w);
    HGDIOBJ before = SelectObject(dc, a->font);
    DrawTextW(dc, a->words, -1, &box, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
    SelectObject(dc, before);
    ReleaseDC(w, dc);
    int most = at(300, dpi);
    return box.bottom > most ? most : box.bottom;
}

// Everything in its place for how fine this screen is. The window keeps its middle, or takes that of the screen when it has none.
static void arrange(Ask *a, HWND w, UINT dpi, const RECT *place) {
    NONCLIENTMETRICSW look = { .cbSize = sizeof look };
    HFONT before = a->font;
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof look, &look, 0, dpi)) a->font = CreateFontIndirectW(&look.lfMessageFont);
    HWND parts[4] = { a->says, a->field, a->yes, a->no };
    for (int i = 0; i < 4; i++) SendMessageW(parts[i], WM_SETFONT, (WPARAM)a->font, TRUE);
    if (before && before != a->font) DeleteObject(before);
    int edge = at(EDGE, dpi), line = at(LINE, dpi), field = at(FIELD, dpi), gap = at(GAP, dpi), button = at(BUTTON, dpi), inner = at(WIDE - 2 * EDGE, dpi), words = height_of(a, w, dpi), y = edge;
    MoveWindow(a->says, edge, y, inner, words, TRUE); y += words + (words ? gap : 0);
    MoveWindow(a->field, edge, y, inner, field, TRUE); y += field + gap;
    MoveWindow(a->yes, edge + inner - 2 * button - gap / 2, y, button, line, TRUE);
    MoveWindow(a->no, edge + inner - button, y, button, line, TRUE); y += line + edge;
    SendMessageW(a->field, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(at(6, dpi), at(6, dpi)));
    RECT all = { 0, 0, at(WIDE, dpi), y };
    AdjustWindowRectExForDpi(&all, (DWORD)GetWindowLongW(w, GWL_STYLE), FALSE, (DWORD)GetWindowLongW(w, GWL_EXSTYLE), dpi);
    int wide = all.right - all.left, high = all.bottom - all.top;
    SetWindowPos(w, HWND_TOPMOST, (place->left + place->right - wide) / 2, (place->top + place->bottom - high) / 2, wide, high, SWP_NOACTIVATE);
}

static HWND part(HWND w, Ask *a, const WCHAR *kind, const WCHAR *words, DWORD style, DWORD more, int id) {
    HWND made = CreateWindowExW(more, kind, words, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, w, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    if (made && a->dark) SetWindowTheme(made, id == FIELD_ID ? L"DarkMode_CFD" : L"DarkMode_Explorer", NULL);
    return made;
}

static void take(Ask *a) {
    WCHAR typed[LETTERS + 1] = { 0 };
    int n = GetWindowTextW(a->field, typed, LETTERS + 1);
    int need = n > 0 ? WideCharToMultiByte(CP_UTF8, 0, typed, n, NULL, 0, NULL, NULL) : 0;
    if (need > 0 && a->out && (uint64_t)need <= a->room) WideCharToMultiByte(CP_UTF8, 0, typed, n, (char *)a->out, need, NULL, NULL);
    a->length = need > 0 ? (uint64_t)need : 0;
    SecureZeroMemory(typed, sizeof typed);
}

// Writes over what the field remembers, which would otherwise stay in memory after it is gone.
static void forget(Ask *a) {
    WCHAR over[LETTERS + 1];
    int n = GetWindowTextLengthW(a->field);
    if (n > LETTERS) n = LETTERS;
    for (int i = 0; i < n; i++) over[i] = L'x';
    over[n] = 0;
    SetWindowTextW(a->field, over);
    SendMessageW(a->field, EM_EMPTYUNDOBUFFER, 0, 0);
    SetWindowTextW(a->field, L"");
}

static LRESULT CALLBACK asks(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    Ask *a = (Ask *)GetWindowLongPtrW(w, GWLP_USERDATA);
    switch (a ? msg : WM_NULL) {
        case WM_COMMAND:
            if (LOWORD(wp) == FIELD_ID && HIWORD(wp) == EN_MAXTEXT) PostMessageW(w, TOO_LONG, 0, 0);
            if (LOWORD(wp) == IDOK) { take(a); a->given = 1; DestroyWindow(w); }
            else if (LOWORD(wp) == IDCANCEL) DestroyWindow(w);
            return 0;
        // Nobody answered. A field for a password does not stay open for ever.
        case WM_TIMER: if (wp == QUITS && !vein_media_stop(2)) return 0; DestroyWindow(w); return 0;
        case WM_CLOSE: DestroyWindow(w); return 0;
        // Windows has cut what was pasted, and a part of a password is none.
        case TOO_LONG: forget(a); MessageBeep(MB_ICONWARNING); return 0;
        case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORBTN:
            SetTextColor((HDC)wp, a->ink);
            SetBkMode((HDC)wp, TRANSPARENT);
            return (LRESULT)(msg == WM_CTLCOLOREDIT ? a->inside : a->back);
        case WM_ERASEBKGND: { RECT all; GetClientRect(w, &all); FillRect((HDC)wp, &all, a->back); return 1; }
        case WM_DPICHANGED: arrange(a, w, HIWORD(wp), (const RECT *)lp); return 0;
        case WM_DESTROY: forget(a); PostQuitMessage(0); return 0;
        default: return DefWindowProcW(w, msg, wp, lp);
    }
}

static int build(Ask *a, HWND w) {
    a->dark = vein_is_dark() != 0;
    BOOL dark = a->dark;
    a->ink = a->dark ? RGB(240, 240, 240) : RGB(26, 26, 26);
    a->back = CreateSolidBrush(a->dark ? RGB(32, 32, 32) : RGB(243, 243, 243));
    a->inside = CreateSolidBrush(a->dark ? RGB(45, 45, 45) : RGB(255, 255, 255));
    // 20 is the dark title bar, on Windows 10 of 2020 and later.
    DwmSetWindowAttribute(w, 20, &dark, sizeof dark);
    a->says = part(w, a, L"STATIC", a->words, SS_NOPREFIX | SS_EDITCONTROL, 0, WORDS_ID);
    a->field = part(w, a, L"EDIT", L"", ES_PASSWORD | ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, FIELD_ID);
    a->yes = part(w, a, L"BUTTON", L"OK", BS_DEFPUSHBUTTON | WS_TABSTOP, 0, IDOK);
    a->no = part(w, a, L"BUTTON", L"Cancel", BS_PUSHBUTTON | WS_TABSTOP, 0, IDCANCEL);
    if (!a->says || !a->field || !a->yes || !a->no) return 0;
    SendMessageW(a->field, EM_SETLIMITTEXT, LETTERS, 0);
    SetWindowLongPtrW(w, GWLP_USERDATA, (LONG_PTR)a);
    return 1;
}

static DWORD ask(Ask *a) {
    WNDCLASSW kind = { .lpfnWndProc = asks, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"VeinSecretClass", .hCursor = LoadCursorW(NULL, IDC_ARROW) };
    RegisterClassW(&kind);
    POINT middle = { 0, 0 };
    HWND front = GetForegroundWindow();
    MONITORINFO on = { .cbSize = sizeof on };
    HMONITOR screen = front ? MonitorFromWindow(front, MONITOR_DEFAULTTOPRIMARY) : MonitorFromPoint(middle, MONITOR_DEFAULTTOPRIMARY);
    if (!GetMonitorInfoW(screen, &on)) return 0;
    HWND w = CreateWindowExW(WS_EX_TOPMOST | WS_EX_DLGMODALFRAME, kind.lpszClassName, a->title, WS_POPUP | WS_CAPTION | WS_SYSMENU, on.rcWork.left, on.rcWork.top, 10, 10, NULL, NULL, kind.hInstance, NULL);
    if (!w) return 0;
    if (build(a, w)) {
        a->made = 1;
        arrange(a, w, GetDpiForWindow(w), &on.rcWork);
        ShowWindow(w, SW_SHOW);
        SetForegroundWindow(w);
        SetFocus(a->field);
        SetTimer(w, 1, LONGEST_WAIT, NULL);
        // Vein that quits waits for this thread.
        SetTimer(w, QUITS, 250, NULL);
        // Return, Escape and Tab do here what they do in every dialog.
        for (MSG m; GetMessageW(&m, NULL, 0, 0) > 0;) {
            if (!IsDialogMessageW(w, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
            // The letters of a password came as messages.
            SecureZeroMemory(&m, sizeof m);
        }
    } else DestroyWindow(w);
    if (a->font) DeleteObject(a->font);
    DeleteObject(a->back);
    DeleteObject(a->inside);
    return 0;
}

// Without a manifest a program gets the buttons and fields of Windows 95. Shell32 has the one that asks for those of today, as its resource 124.
static DWORD WINAPI ask_in_style(LPVOID with) {
    WCHAR shell[MAX_PATH + 20];
    UINT n = GetSystemDirectoryW(shell, MAX_PATH);
    wcscpy(shell + (n < MAX_PATH ? n : 0), L"\\shell32.dll");
    ACTCTXW wanted = { .cbSize = sizeof wanted, .dwFlags = ACTCTX_FLAG_RESOURCE_NAME_VALID, .lpSource = shell, .lpResourceName = MAKEINTRESOURCEW(124) };
    HANDLE style = CreateActCtxW(&wanted);
    ULONG_PTR cookie = 0;
    int on = style != INVALID_HANDLE_VALUE && ActivateActCtx(style, &cookie);
    HMODULE controls = on ? LoadLibraryExW(L"comctl32.dll", NULL, 0) : NULL;
    BOOL (WINAPI *start)(const INITCOMMONCONTROLSEX *) = controls ? (BOOL (WINAPI *)(const INITCOMMONCONTROLSEX *))(void *)GetProcAddress(controls, "InitCommonControlsEx") : NULL;
    if (start) start(&(INITCOMMONCONTROLSEX){ sizeof(INITCOMMONCONTROLSEX), ICC_STANDARD_CLASSES });
    ask(with);
    if (controls) FreeLibrary(controls);
    if (on) DeactivateActCtx(0, cookie);
    if (style != INVALID_HANDLE_VALUE) ReleaseActCtx(style);
    return 0;
}

static WCHAR *words_of(const uint8_t *s, size_t n, size_t most) {
    WCHAR *wide = s && n && n < 65536 ? vein_utf8_to_wide(s, n) : NULL;
    if (wide && wcslen(wide) > most) wide[most] = 0;
    return wide;
}

uint64_t vein_ask_secret(const uint8_t *title, size_t tn, const uint8_t *words, size_t wn, uint8_t *out, uint64_t room) {
    static volatile LONG open;
    // A test has nobody who could answer, and a second question would cover the first.
    if (vein_test_mode() || InterlockedExchange(&open, 1)) return NO_ANSWER;
    WCHAR *head = words_of(title, tn, 120), *body = words_of(words, wn, 1000), none[] = L"", vein[] = L"Vein";
    Ask a = { .title = head ? head : vein, .words = body ? body : none, .out = out, .room = room };
    HANDLE thread = CreateThread(NULL, 0, ask_in_style, &a, 0, NULL);
    if (thread) { WaitForSingleObject(thread, INFINITE); CloseHandle(thread); }
    free(head);
    free(body);
    InterlockedExchange(&open, 0);
    return !a.made ? UINT64_MAX : a.given ? a.length : NO_ANSWER;
}
