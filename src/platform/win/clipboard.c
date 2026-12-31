// The clipboard on Windows: hearing about copies, the marks of what is private, putting things back, and pressing paste.
#include "vein_win.h"
#include "../test_store.h"
#include <psapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdlib.h>
#include <string.h>

enum { TEXT_MAX = 500 * 1024, PNG_MAX = 40 * 1024 * 1024, DIB_MAX = 140 * 1024 * 1024 };

// What was copied: 1 text, 2 files, 3 a picture as a file in memory.
typedef struct { uint32_t kind; uint8_t *data; size_t size; char app[256], owner[256]; } Copy;
static SRWLOCK g_lock = SRWLOCK_INIT;
static Copy g_new, g_taken;
// Which listener is the current one. An older one may still wait for a program that hangs, and must not add anything.
static LONG g_turn;
static DWORD g_watch_id;
static UINT g_fmt_exclude, g_fmt_history, g_fmt_cloud, g_fmt_ignore, g_fmt_png, g_fmt_own;

static void init_formats(void) {
    if (!g_fmt_exclude) g_fmt_exclude = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    if (!g_fmt_history) g_fmt_history = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
    if (!g_fmt_cloud) g_fmt_cloud = RegisterClipboardFormatW(L"CanUploadToCloudClipboard");
    if (!g_fmt_ignore) g_fmt_ignore = RegisterClipboardFormatW(L"Clipboard Viewer Ignore");
    if (!g_fmt_png) g_fmt_png = RegisterClipboardFormatW(L"PNG");
    if (!g_fmt_own) {
        // A name that only this running Vein uses, by which it knows its own copies again.
        WCHAR name[64];
        wsprintfW(name, L"VeinOwn-%lu-%lu", GetCurrentProcessId(), GetTickCount());
        g_fmt_own = RegisterClipboardFormatW(name);
    }
}

// Windows lets two threads of one program open it at the same time, and the first to close it closes it for both. So this lock belongs to it.
static SRWLOCK g_open = SRWLOCK_INIT;

BOOL vein_open_clipboard(int tries) {
    for (int i = 0; i < tries; i++) {
        if (TryAcquireSRWLockExclusive(&g_open)) {
            if (OpenClipboard(NULL)) return TRUE;
            ReleaseSRWLockExclusive(&g_open);
        }
        Sleep(10);
    }
    return FALSE;
}

// A program can give what it copied only once somebody asks.
static int answers(HWND owner) {
    DWORD_PTR said = 0;
    return !owner || SendMessageTimeoutW(owner, WM_NULL, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 1000, &said) != 0;
}

BOOL vein_open_clipboard_to_read(int tries) { return answers(GetClipboardOwner()) && vein_open_clipboard(tries); }

void vein_close_clipboard(void) {
    CloseClipboard();
    ReleaseSRWLockExclusive(&g_open);
}

uint32_t vein_clip_access(void) { return 2; }

static void program_of(HWND w, char *name, int room) {
    WCHAR path[1024];
    name[0] = '\0';
    if (vein_owner(w, path, 1024)) vein_to_utf8(vein_leaf(path), name, (size_t)room);
}

// Whether a mark stands there that says no.
static int says_no(UINT mark) {
    if (!IsClipboardFormatAvailable(mark)) return 0;
    HANDLE h = GetClipboardData(mark);
    const DWORD *flag = h && GlobalSize(h) >= sizeof(DWORD) ? (const DWORD *)GlobalLock(h) : NULL;
    int deny = !flag || *flag == 0;
    if (flag) GlobalUnlock(h);
    return deny;
}

// The marks that password managers put on what must not be kept. What must not go to other computers is not kept either, because Vein can share its history between them.
static int is_private(void) {
    return IsClipboardFormatAvailable(g_fmt_exclude) || IsClipboardFormatAvailable(g_fmt_ignore) || says_no(g_fmt_history) || says_no(g_fmt_cloud);
}

static void wipe(Copy *c) {
    if (c->data) SecureZeroMemory(c->data, c->size);
    free(c->data);
    memset(c, 0, sizeof *c);
}

static int keep_text(const WCHAR *w, int letters, Copy *c) {
    int need = letters > 0 && letters <= TEXT_MAX ? WideCharToMultiByte(CP_UTF8, 0, w, letters, NULL, 0, NULL, NULL) : 0;
    if (need <= 0 || need > TEXT_MAX || !(c->data = (uint8_t *)malloc((size_t)need))) return 0;
    WideCharToMultiByte(CP_UTF8, 0, w, letters, (char *)c->data, need, NULL, NULL);
    c->size = (size_t)need;
    return 1;
}

// One path a line, from a clipboard that is open. NULL when there are no files, or more than anyone wants in a list.
WCHAR *vein_dropped(int *letters) {
    HANDLE h = GetClipboardData(CF_HDROP);
    size_t size = h ? GlobalSize(h) : 0;
    const DROPFILES *drop = size > sizeof(DROPFILES) ? (const DROPFILES *)GlobalLock(h) : NULL;
    WCHAR *all = NULL;
    *letters = 0;
    // Read from the memory itself: asking Windows for each name begins at the first one every time.
    if (drop && drop->fWide && drop->pFiles >= sizeof(DROPFILES) && drop->pFiles < size && drop->pFiles % sizeof(WCHAR) == 0) {
        const WCHAR *names = (const WCHAR *)((const uint8_t *)drop + drop->pFiles);
        size_t room = (size - drop->pFiles) / sizeof(WCHAR), end = 0;
        while (end < room && !(names[end] == 0 && (end == 0 || names[end - 1] == 0))) end++;
        // Each name ends with a zero, which becomes the line end. The last one goes.
        if (end > 1 && end <= TEXT_MAX && (all = (WCHAR *)malloc(end * sizeof(WCHAR)))) {
            for (size_t i = 0; i < end; i++) all[i] = names[i] ? names[i] : L'\n';
            *letters = (int)(all[end - 1] == L'\n' ? end - 1 : end);
        }
    }
    if (drop) GlobalUnlock(h);
    return all;
}

static int keep_picture(UINT format, size_t most, int is_dib, Copy *c) {
    HANDLE h = GetClipboardData(format);
    size_t size = h ? GlobalSize(h) : 0;
    const void *data = size > 40 && size <= most ? GlobalLock(h) : NULL;
    if (!data) return 0;
    c->data = vein_image_file(data, size, is_dib, &c->size);
    GlobalUnlock(h);
    return c->data != NULL;
}

// A copy that is not kept: marked as private, too large, or of an unknown kind. It is told without anything of it, because the one before is not what was copied last any more.
enum { COPY_UNKEPT = 4 };

// The number of the copy that was read last.
static _Thread_local DWORD seen;

// Reads what was just copied. The program that has it may take its time, so this is never done by the loop of Vein.
// 0 when it could not be read yet.
static int take_in(LONG turn) {
    if (!vein_open_clipboard_to_read(100)) return 0;
    // Open means that nothing newer can arrive while this is read.
    DWORD now = GetClipboardSequenceNumber();
    Copy c = { 0 };
    int own = IsClipboardFormatAvailable(g_fmt_own), marked = is_private();
    if (now != seen && !own && !marked) {
        program_of(GetForegroundWindow(), c.app, sizeof c.app);
        program_of(GetClipboardOwner(), c.owner, sizeof c.owner);
        if (IsClipboardFormatAvailable(CF_HDROP)) {
            int letters = 0;
            WCHAR *all = vein_dropped(&letters);
            if (all && keep_text(all, letters, &c)) c.kind = 2;
            free(all);
        }
        if (!c.kind && IsClipboardFormatAvailable(CF_UNICODETEXT)) {
            HANDLE h = GetClipboardData(CF_UNICODETEXT);
            const WCHAR *w = h ? (const WCHAR *)GlobalLock(h) : NULL;
            // Another program made this, so the zero at its end is not taken for granted.
            if (w) {
                if (keep_text(w, (int)wcsnlen(w, GlobalSize(h) / sizeof(WCHAR)), &c)) c.kind = 1;
                GlobalUnlock(h);
            }
        } else if (!c.kind && IsClipboardFormatAvailable(g_fmt_png) && keep_picture(g_fmt_png, PNG_MAX, 0, &c)) c.kind = 3;
        else if (!c.kind && IsClipboardFormatAvailable(CF_DIB) && keep_picture(CF_DIB, DIB_MAX, 1, &c)) c.kind = 3;
    }
    if (now != seen && !c.kind && !own) c.kind = COPY_UNKEPT;
    // Some programs make what they copied only when it is asked for, and that counts as a change too.
    seen = GetClipboardSequenceNumber();
    vein_close_clipboard();
    AcquireSRWLockExclusive(&g_lock);
    int keep = c.kind && turn == g_turn;
    if (keep) { wipe(&g_new); g_new = c; }
    ReleaseSRWLockExclusive(&g_lock);
    if (keep) vein_post(EV_CLIP);
    else wipe(&c);
    return 1;
}

// Nobody can tell yet what was copied. The one before is not what was copied last in any case.
static void tell_unread(LONG turn) {
    // One copy can be told twice, and the first time was enough then.
    if (IsClipboardFormatAvailable(g_fmt_own) || GetClipboardSequenceNumber() == seen) return;
    AcquireSRWLockExclusive(&g_lock);
    int keep = turn == g_turn;
    if (keep) { wipe(&g_new); g_new.kind = COPY_UNKEPT; }
    ReleaseSRWLockExclusive(&g_lock);
    if (keep) vein_post(EV_CLIP);
}

// A program that is busy for a moment answers later, so a copy is asked for again, once a second for half a minute.
enum { AGAIN = 1, AGAIN_MOST = 30 };

static LRESULT CALLBACK watch_proc(HWND w, UINT message, WPARAM a, LPARAM b) {
    static _Thread_local int tries;
    if (message == WM_CLIPBOARDUPDATE || (message == WM_TIMER && a == AGAIN)) {
        if (message == WM_CLIPBOARDUPDATE) tries = 0;
        LONG turn = (LONG)GetWindowLongPtrW(w, GWLP_USERDATA);
        int done = take_in(turn);
        if (!done && tries == 0) tell_unread(turn);
        if (done || ++tries > AGAIN_MOST) KillTimer(w, AGAIN); else SetTimer(w, AGAIN, 1000, NULL);
        return 0;
    }
    return DefWindowProcW(w, message, a, b);
}

// Windows tells a window about each copy, so this thread sleeps in between.
typedef struct { HANDLE ready; LONG turn; BOOL *hears; } Start;
static DWORD WINAPI watch_loop(LPVOID with) {
    Start start = *(Start *)with;
    WNDCLASSW c = { .lpfnWndProc = watch_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"VeinClipboard" };
    RegisterClassW(&c);
    HWND w = CreateWindowExW(0, c.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, c.hInstance, NULL);
    if (w) SetWindowLongPtrW(w, GWLP_USERDATA, start.turn);
    BOOL on = w && AddClipboardFormatListener(w);
    MSG m;
    PeekMessageW(&m, NULL, WM_USER, WM_USER, PM_NOREMOVE);
    *start.hears = on;
    SetEvent(start.ready);
    while (on && GetMessageW(&m, NULL, 0, 0) > 0) DispatchMessageW(&m);
    if (on) RemoveClipboardFormatListener(w);
    if (w) DestroyWindow(w);
    return 0;
}

void vein_clip_watch(uint32_t on) {
    if (vein_test_mode()) return;
    init_formats();
    if (on && g_watch_id) return;
    AcquireSRWLockExclusive(&g_lock);
    LONG turn = ++g_turn;
    wipe(&g_new);
    ReleaseSRWLockExclusive(&g_lock);
    if (on) {
        BOOL hears = FALSE;
        Start start = { CreateEventW(NULL, TRUE, FALSE, NULL), turn, &hears };
        HANDLE thread = start.ready ? CreateThread(NULL, 0, watch_loop, &start, 0, &g_watch_id) : NULL;
        // The thread has to have a queue before it can be told to stop.
        if (thread) { WaitForSingleObject(start.ready, INFINITE); CloseHandle(thread); }
        // It can be asked for again then.
        if (!hears) g_watch_id = 0;
        if (start.ready) CloseHandle(start.ready);
    } else if (g_watch_id) {
        // Not waited for: it may be reading from a program that hangs.
        PostThreadMessageW(g_watch_id, WM_QUIT, 0, 0);
        g_watch_id = 0;
    }
}

uint32_t vein_clip_take(void) {
    if (vein_test_mode()) return 0;
    wipe(&g_taken);
    AcquireSRWLockExclusive(&g_lock);
    g_taken = g_new;
    memset(&g_new, 0, sizeof g_new);
    ReleaseSRWLockExclusive(&g_lock);
    if (g_taken.kind == 3) {
        if (!vein_hold_image(g_taken.data, g_taken.size)) { wipe(&g_taken); g_taken.kind = COPY_UNKEPT; }
        else { g_taken.data = NULL; g_taken.size = 0; }
    }
    return g_taken.kind;
}

// The text (0), the app in front (1 and 2), and the program that copied (3), which can be another one.
uint64_t vein_clip_get(uint32_t which, uint8_t *out, size_t room) {
    if (vein_test_mode()) return 0;
    const void *src = which == 0 ? (const void *)g_taken.data : which == 3 ? g_taken.owner : g_taken.app;
    size_t len = which == 0 ? g_taken.size : strlen((const char *)src);
    if (out && len > 0 && room >= len) memcpy(out, src, len);
    return (uint64_t)len;
}

// One thing for the clipboard, in memory that Windows takes over.
static HGLOBAL block(const void *data, size_t size) {
    HGLOBAL mem = data && size ? GlobalAlloc(GMEM_MOVEABLE, size) : NULL;
    void *to = mem ? GlobalLock(mem) : NULL;
    if (!to) { if (mem) GlobalFree(mem); return NULL; }
    memcpy(to, data, size);
    GlobalUnlock(mem);
    return mem;
}

// Windows keeps a history of copies and can send them to other computers. These marks keep a secret out of both, and out of the histories of other
// programs. They are set before the clipboard is let go, so that nobody sees the text without them.
static int mark_secret(void) {
    const UINT marks[3] = { g_fmt_exclude, g_fmt_history, g_fmt_cloud };
    const DWORD no = 0;
    for (int i = 0; i < 3; i++) {
        HGLOBAL mark = block(&no, sizeof no);
        if (!mark || !SetClipboardData(marks[i], mark)) { if (mark) GlobalFree(mark); return 0; }
    }
    return 1;
}

// Replaces what is on the clipboard with up to two kinds of the same thing.
static int32_t put_marked(UINT format, HGLOBAL mem, UINT second, HGLOBAL more, int secret) {
    init_formats();
    BOOL ok = mem && vein_open_clipboard(20);
    if (ok) {
        EmptyClipboard();
        ok = (!secret || mark_secret()) && SetClipboardData(format, mem) != NULL;
        if (ok) mem = NULL;
        if (ok && more && SetClipboardData(second, more)) more = NULL;
        HGLOBAL mark = ok ? block("own", 4) : NULL;
        if (mark && !SetClipboardData(g_fmt_own, mark)) GlobalFree(mark);
        vein_close_clipboard();
    }
    // Nobody took it, so nothing of a secret may stay behind.
    if (mem && secret) { void *left = GlobalLock(mem); if (left) { SecureZeroMemory(left, GlobalSize(mem)); GlobalUnlock(mem); } }
    if (mem) GlobalFree(mem);
    if (more) GlobalFree(more);
    return ok ? 1 : 0;
}

static int32_t put(UINT format, HGLOBAL mem, UINT second, HGLOBAL more) { return put_marked(format, mem, second, more, 0); }

int32_t vein_clip_put_files(const uint8_t *s, size_t n) {
    WCHAR *list = vein_test_mode() ? NULL : vein_utf8_to_wide(s, n);
    size_t letters = list ? wcslen(list) : 0;
    uint8_t *all = letters ? (uint8_t *)calloc(1, sizeof(DROPFILES) + (letters + 2) * sizeof(WCHAR)) : NULL;
    size_t at = 0;
    if (all) {
        DROPFILES *head = (DROPFILES *)all;
        head->pFiles = sizeof(DROPFILES);
        head->fWide = TRUE;
        WCHAR *to = (WCHAR *)(all + sizeof(DROPFILES)), *rest = NULL;
        for (WCHAR *path = wcstok(list, L"\n", &rest); path; path = wcstok(NULL, L"\n", &rest)) {
            if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) continue;
            wcscpy(to + at, path);
            at += wcslen(path) + 1;
        }
    }
    int32_t ok = at ? put(CF_HDROP, block(all, sizeof(DROPFILES) + (at + 1) * sizeof(WCHAR)), 0, NULL) : 0;
    free(all);
    free(list);
    return ok;
}

int32_t vein_clip_put_image(const uint8_t *s, size_t n) {
    if (vein_test_mode()) return 0;
    init_formats();
    uint8_t *png = NULL, *dib = NULL;
    size_t png_size = 0, dib_size = 0;
    int32_t ok = 0;
    // Browsers and drawing programs take the PNG, older ones only the plain pixels.
    if (vein_image_for_clipboard(s, n, &png, &png_size, &dib, &dib_size)) ok = put(g_fmt_png, block(png, png_size), CF_DIBV5, block(dib, dib_size));
    free(png);
    free(dib);
    return ok;
}

static int32_t copy_words(const uint8_t *s, size_t n, int secret) {
    if (vein_test_mode()) return vein_test_copy(s, n);
    WCHAR *w = vein_utf8_to_wide(s, n);
    size_t size = w ? (wcslen(w) + 1) * sizeof(WCHAR) : 0;
    int32_t ok = w ? put_marked(CF_UNICODETEXT, block(w, size), 0, NULL, secret) : 0;
    if (w) SecureZeroMemory(w, size);
    free(w);
    return ok;
}

int32_t vein_copy(const uint8_t *s, size_t n) { return copy_words(s, n, 0); }
int32_t vein_copy_secret(const uint8_t *s, size_t n) { return copy_words(s, n, 1); }
