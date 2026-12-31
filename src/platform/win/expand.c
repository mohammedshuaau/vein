// Keywords typed in other apps. A thread with the hook only notes which key it was, because every key press of the computer waits for it. A second thread
// works out the letter and compares. Nothing here is written anywhere, and the last letters are forgotten at every chance.
#include "vein_win.h"
#include "../test_store.h"
#include "expand_ring.h"
#include "expand.h"
#include <shlwapi.h>

enum { QUEUE = 64, QUIET = 10000, FRESH = 2000, KEPT = 120000, READY_WAIT = 3000, FRONT_WAIT = 300, STEP = 10, MOUSE = WM_APP + 1 };
// On every key that Vein presses to take letters back, so that it does not hear itself.
#define OWN_MARK ((ULONG_PTR)0x5645494e)

// `vk` 0: something happened after which the letters before no longer count.
typedef struct { DWORD vk, scan, time; LONG number; HWND window; uint8_t shift, ctrl, alt, win, caps; } Press;
// Where a keyword was typed, and which press ended it.
typedef struct { ULONGLONG at; HWND window, focus; LONG number; char word[WORD_LETTERS_MOST * 4 + 1]; } Place;

static SRWLOCK g_calls = SRWLOCK_INIT, g_words_lock = SRWLOCK_INIT, g_lock = SRWLOCK_INIT;
static ExpandWords g_words;
static Press g_queue[QUEUE];
static int g_first, g_waiting, g_lost;
static Place g_found, g_taken;
static volatile LONG g_presses, g_on;
static HANDLE g_wake, g_ready, g_hearing, g_working;
static DWORD g_hearing_id;
static HHOOK g_mouse;

static void push(const Press *p) {
    AcquireSRWLockExclusive(&g_lock);
    if (g_waiting < QUEUE) g_queue[(g_first + g_waiting++) % QUEUE] = *p; else g_lost = 1;
    ReleaseSRWLockExclusive(&g_lock);
    SetEvent(g_wake);
}

static int take(Press *p) {
    AcquireSRWLockExclusive(&g_lock);
    int some = g_waiting > 0;
    if (g_lost) {
        // Letters are missing, so nothing that is left makes sense.
        SecureZeroMemory(g_queue, sizeof g_queue);
        g_waiting = g_lost = 0; some = 1;
        memset(p, 0, sizeof *p);
    } else if (some) {
        *p = g_queue[g_first];
        SecureZeroMemory(&g_queue[g_first], sizeof *g_queue);
        g_first = (g_first + 1) % QUEUE; g_waiting--;
    }
    ReleaseSRWLockExclusive(&g_lock);
    return some;
}

static int held(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }

// The low bit says that a button was pressed since somebody last asked. Another program can have asked first, so a half typed keyword has a hook as well.
static int was_clicked(void) {
    int any = 0;
    for (int key = VK_LBUTTON; key <= VK_XBUTTON2; key++) if (key != VK_CANCEL && (GetAsyncKeyState(key) & 1)) any = 1;
    return any;
}

static int only_changes_others(DWORD vk) {
    return (vk >= VK_SHIFT && vk <= VK_MENU) || (vk >= VK_LSHIFT && vk <= VK_RMENU) || vk == VK_LWIN || vk == VK_RWIN || vk == VK_CAPITAL || vk == VK_NUMLOCK || vk == VK_SCROLL;
}

static LRESULT CALLBACK on_key(int code, WPARAM wp, LPARAM lp) {
    const KBDLLHOOKSTRUCT *k = (const KBDLLHOOKSTRUCT *)lp;
    if (code == HC_ACTION && (wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN) && k->dwExtraInfo != OWN_MARK && !only_changes_others(k->vkCode)) {
        Press p = { .time = k->time, .window = GetForegroundWindow() };
        DWORD pid = 0;
        if (p.window) GetWindowThreadProcessId(p.window, &pid);
        // What is typed into Vein is not even noted.
        if (p.window && pid != GetCurrentProcessId()) {
            p.number = InterlockedIncrement(&g_presses);
            if (was_clicked()) { Press forget = { 0 }; push(&forget); }
            p.vk = k->vkCode; p.scan = k->scanCode;
            p.shift = (uint8_t)held(VK_SHIFT); p.ctrl = (uint8_t)held(VK_CONTROL); p.alt = (uint8_t)held(VK_MENU);
            p.win = (uint8_t)(held(VK_LWIN) || held(VK_RWIN)); p.caps = (uint8_t)(GetKeyState(VK_CAPITAL) & 1);
        }
        push(&p);
    }
    return CallNextHookEx(NULL, code, wp, lp);
}

static LRESULT CALLBACK on_mouse(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && (wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN || wp == WM_MBUTTONDOWN || wp == WM_XBUTTONDOWN)) { Press p = { 0 }; push(&p); }
    return CallNextHookEx(NULL, code, wp, lp);
}

// Every movement of the mouse would pass through here too, so this hook stands only while a keyword is typed in part.
static void watch_mouse(int on) {
    if (on && !g_mouse) g_mouse = SetWindowsHookExW(WH_MOUSE_LL, on_mouse, GetModuleHandleW(NULL), 0);
    else if (!on && g_mouse) { UnhookWindowsHookEx(g_mouse); g_mouse = NULL; }
}

static DWORD WINAPI hear(LPVOID with) {
    (void)with;
    MSG m;
    // This makes the queue for messages, and only then can others send some.
    PeekMessageW(&m, NULL, WM_USER, WM_USER, PM_NOREMOVE);
    // A busy computer must not make typing slow.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    HHOOK keys = SetWindowsHookExW(WH_KEYBOARD_LL, on_key, GetModuleHandleW(NULL), 0);
    if (keys) InterlockedExchange(&g_on, 1);
    SetEvent(g_ready);
    while (keys && GetMessageW(&m, NULL, 0, 0) > 0) if (m.message == MOUSE) watch_mouse(m.wParam != 0);
    watch_mouse(0);
    if (keys) UnhookWindowsHookEx(keys);
    return 0;
}

static HWND focus_of(HWND window) {
    GUITHREADINFO info = { .cbSize = sizeof info };
    return window && GetGUIThreadInfo(GetWindowThreadProcessId(window, NULL), &info) && info.hwndFocus ? info.hwndFocus : window;
}

static void found(const Press *p, HWND focus, const ExpandWord *w) {
    Place at = { .at = GetTickCount64(), .window = p->window, .focus = focus, .number = p->number };
    WCHAR wide[WORD_UNITS + 1] = { 0 };
    memcpy(wide, w->units, w->len * sizeof *wide);
    if (vein_is_secret_field(focus) || !vein_to_utf8(wide, at.word, sizeof at.word)) return;
    AcquireSRWLockExclusive(&g_lock);
    g_found = at;
    ReleaseSRWLockExclusive(&g_lock);
    vein_post(EV_EXPAND);
}

typedef struct { ExpandRing ring; HWND window, focus; WCHAR dead; DWORD last; int mouse; } Typed;

static void forget(Typed *t) { expand_forget(&t->ring); t->dead = 0; }

// The letters of one press go into the ring. 0 when it was something else than a letter.
static int spell(Typed *t, const Press *p, int most) {
    WCHAR made[8] = { 0 };
    if (p->vk == VK_BACK) { if (p->ctrl || p->alt || p->win) return 0; if (!t->dead) expand_back(&t->ring); t->dead = 0; return 1; }
    int n = p->vk == VK_PACKET ? 1 : vein_letters_of(p->vk, p->scan, p->shift, p->ctrl, p->alt, p->caps, t->focus, &t->dead, made, ARRAYSIZE(made));
    if (p->vk == VK_PACKET) made[0] = (WCHAR)p->scan;
    // With Ctrl and Alt together many keyboards write more signs. With one of them it is a shortcut.
    else if (p->win || p->ctrl != p->alt) { t->dead = 0; n = 0; }
    if (n == 0) return t->dead != 0;
    for (int i = 0; i < n; i++) { if (made[i] < 32 || made[i] == 127) return 0; expand_add(&t->ring, made[i], most); }
    SecureZeroMemory(made, sizeof made);
    return 1;
}

static void heard(Typed *t, const Press *p) {
    HWND focus = focus_of(p->window);
    if (!p->vk || p->window != t->window || focus != t->focus || p->time - t->last > QUIET) forget(t);
    t->window = p->window; t->focus = focus; t->last = p->time;
    int half = 0;
    if (p->vk && !vein_hides_letters(focus)) {
        AcquireSRWLockShared(&g_words_lock);
        ExpandWord whole = { 0 };
        if (!spell(t, p, g_words.longest)) forget(t);
        int which = t->ring.len ? expand_match(&t->ring, &g_words) : -1;
        if (which >= 0) whole = g_words.words[which];
        half = which < 0 && expand_half(&t->ring, &g_words);
        ReleaseSRWLockShared(&g_words_lock);
        // Asking about the field can take a while, and new words must not wait for it.
        if (which >= 0) { forget(t); found(p, focus, &whole); }
    } else forget(t);
    if (half != t->mouse) { t->mouse = half; PostThreadMessageW(g_hearing_id, MOUSE, (WPARAM)half, 0); }
}

static DWORD WINAPI work(LPVOID with) {
    (void)with;
    Typed t = { 0 };
    Press p;
    vein_field_begin();
    while (InterlockedCompareExchange(&g_on, 0, 0)) {
        if (WaitForSingleObject(g_wake, t.ring.len || t.dead ? QUIET : INFINITE) == WAIT_TIMEOUT) { memset(&p, 0, sizeof p); heard(&t, &p); }
        while (take(&p)) heard(&t, &p);
    }
    vein_field_end();
    forget(&t);
    SecureZeroMemory(&p, sizeof p);
    return 0;
}

static int stop(void) {
    InterlockedExchange(&g_on, 0);
    if (g_hearing) PostThreadMessageW(g_hearing_id, WM_QUIT, 0, 0);
    if (g_wake) SetEvent(g_wake);
    HANDLE *both[2] = { &g_hearing, &g_working };
    for (int i = 0; i < 2; i++) {
        if (*both[i] && WaitForSingleObject(*both[i], READY_WAIT) != WAIT_OBJECT_0) return 0;
        if (*both[i]) CloseHandle(*both[i]);
        *both[i] = NULL;
    }
    AcquireSRWLockExclusive(&g_lock);
    SecureZeroMemory(g_queue, sizeof g_queue);
    SecureZeroMemory(&g_found, sizeof g_found);
    SecureZeroMemory(&g_taken, sizeof g_taken);
    g_waiting = g_lost = 0;
    ReleaseSRWLockExclusive(&g_lock);
    return 1;
}

static int begin(void) {
    if (!g_wake) g_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!g_ready) g_ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!g_wake || !g_ready || !stop()) return 0;
    g_hearing = CreateThread(NULL, 0, hear, NULL, 0, &g_hearing_id);
    if (g_hearing) WaitForSingleObject(g_ready, READY_WAIT);
    if (InterlockedCompareExchange(&g_on, 0, 0)) g_working = CreateThread(NULL, 0, work, NULL, 0, NULL);
    if (g_working) return 1;
    stop();
    return 0;
}

int32_t vein_expand_watch(const uint8_t *words, size_t n, uint32_t ask) {
    (void)ask;
    // A test must not listen to the keyboard of whoever sits there.
    if (vein_test_mode()) return 0;
    ExpandWords next = { 0 };
    if (words && n && n <= 1 << 20 && !expand_read_words(words, n, &next)) return 0;
    AcquireSRWLockExclusive(&g_calls);
    AcquireSRWLockExclusive(&g_words_lock);
    ExpandWords before = g_words;
    g_words = next;
    ReleaseSRWLockExclusive(&g_words_lock);
    free(before.words);
    int ok = next.count == 0 ? stop() : InterlockedCompareExchange(&g_on, 0, 0) ? 1 : begin();
    ReleaseSRWLockExclusive(&g_calls);
    return ok;
}

// Whether everything still is as it was right after the keyword.
static int still_there(const Place *p, ULONGLONG most) {
    return p->window && GetTickCount64() - p->at <= most && GetForegroundWindow() == p->window && focus_of(p->window) == p->focus && InterlockedCompareExchange(&g_presses, 0, 0) == p->number;
}

uint64_t vein_expand_found(uint8_t *out, uint64_t room) {
    AcquireSRWLockExclusive(&g_lock);
    uint64_t n = strlen(g_found.word);
    if (n && (!still_there(&g_found, FRESH) || vein_hides_letters(g_found.focus))) n = 0;
    if (n && out && n <= room) { memcpy(out, g_found.word, n); g_taken = g_found; }
    // Too little room is no answer yet.
    if (n == 0 || (out && n <= room)) SecureZeroMemory(&g_found, sizeof g_found);
    ReleaseSRWLockExclusive(&g_lock);
    return n;
}

int32_t vein_erase(uint32_t count) {
    if (count == 0 || count > WORD_LETTERS_MOST || vein_test_mode()) return 0;
    AcquireSRWLockExclusive(&g_lock);
    Place at = g_taken;
    SecureZeroMemory(&g_taken, sizeof g_taken);
    ReleaseSRWLockExclusive(&g_lock);
    // Vein may have asked something in between, and its window goes away only now.
    for (int waited = 0; at.window && GetForegroundWindow() != at.window && waited < FRONT_WAIT; waited += STEP) Sleep(STEP);
    // With Ctrl still down, one press would take a whole word.
    if (!still_there(&at, KEPT) || !vein_keys_let_go() || !still_there(&at, KEPT)) return 0;
    INPUT in[WORD_LETTERS_MOST * 2] = { 0 };
    for (uint32_t i = 0; i < count * 2; i++) {
        in[i].type = INPUT_KEYBOARD;
        in[i].ki.wVk = VK_BACK;
        in[i].ki.wScan = (WORD)MapVirtualKeyW(VK_BACK, MAPVK_VK_TO_VSC);
        in[i].ki.dwFlags = i & 1 ? KEYEVENTF_KEYUP : 0;
        in[i].ki.dwExtraInfo = OWN_MARK;
    }
    return SendInput(count * 2, in, sizeof *in) == count * 2;
}
