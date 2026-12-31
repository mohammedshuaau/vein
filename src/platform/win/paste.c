// Pressing paste in the app in front, on a thread of its own: Vein's window has to be gone first, and Vein goes on meanwhile.
#include "vein_win.h"
#include "../test_store.h"

enum { STEP = 20, LONGEST = 1500, SETTLE = 60 };

static int is_own(HWND w) {
    DWORD pid = 0;
    if (w) GetWindowThreadProcessId(w, &pid);
    return pid == GetCurrentProcessId();
}

// Whether a key that changes the meaning of others is still down, as after a shortcut.
static int holds_keys(void) {
    const int keys[5] = { VK_SHIFT, VK_CONTROL, VK_MENU, VK_LWIN, VK_RWIN };
    for (int i = 0; i < 5; i++) if (GetAsyncKeyState(keys[i]) & 0x8000) return 1;
    return 0;
}

int vein_keys_let_go(void) {
    for (int waited = 0; holds_keys(); waited += STEP) { if (waited >= LONGEST) return 0; Sleep(STEP); }
    return 1;
}

static DWORD WINAPI press(LPVOID with) {
    uint32_t steps = (uint32_t)(uintptr_t)with;
    HWND to = GetForegroundWindow();
    // For a moment nobody has the keyboard, and before that it is Vein.
    for (int waited = 0; (!to || is_own(to)) && waited < LONGEST; waited += STEP) { Sleep(STEP); to = GetForegroundWindow(); }
    Sleep(SETTLE);
    // With them the app would see another shortcut. The text stays on the clipboard when they are not let go.
    if (!vein_keys_let_go()) return 0;
    if (!to || is_own(to) || vein_is_taskbar(to) || GetForegroundWindow() != to) return 0;
    INPUT in[4] = { 0 };
    for (int i = 0; i < 4; i++) in[i].type = INPUT_KEYBOARD;
    in[0].ki.wVk = in[3].ki.wVk = VK_CONTROL;
    in[1].ki.wVk = in[2].ki.wVk = 'V';
    in[2].ki.dwFlags = in[3].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(4, in, sizeof(INPUT));
    if (steps == 0) return 0;
    Sleep(35);
    if (GetForegroundWindow() != to || holds_keys()) return 0;
    INPUT left[2] = { 0 };
    left[0].type = left[1].type = INPUT_KEYBOARD;
    left[0].ki.wVk = left[1].ki.wVk = VK_LEFT;
    left[1].ki.dwFlags = KEYEVENTF_KEYUP;
    for (uint32_t i = 0; i < steps; i++) SendInput(2, left, sizeof(INPUT));
    return 0;
}

static DWORD rights_of(HANDLE process) {
    HANDLE token = NULL;
    BYTE room[256];
    DWORD size = 0, level = 0;
    if (!process || !OpenProcessToken(process, TOKEN_QUERY, &token)) return 0;
    if (GetTokenInformation(token, TokenIntegrityLevel, room, sizeof room, &size)) {
        PSID sid = ((TOKEN_MANDATORY_LABEL *)room)->Label.Sid;
        level = *GetSidSubAuthority(sid, (DWORD)(*GetSidSubAuthorityCount(sid) - 1));
    }
    CloseHandle(token);
    return level;
}

// Windows lets no program press keys in one that has more rights, such as one that runs as administrator, and says nothing about it.
static int takes_keys(HWND window) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    HANDLE process = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : NULL;
    DWORD theirs = rights_of(process);
    if (process) CloseHandle(process);
    return theirs != 0 && theirs <= rights_of(GetCurrentProcess());
}

uint32_t vein_can_paste(uint32_t ask) {
    if (vein_test_mode()) return 0;
    if (ask == 4) vein_note_shortcut();
    // A click on Vein's icon leaves the taskbar in front. Which window behind it had the keyboard is only a guess, and a wrong one would get the text.
    if (ask == 3 && vein_from_taskbar()) return 0;
    HWND to = ask == 3 ? vein_target() : NULL;
    return !to || takes_keys(to);
}

void vein_paste(uint32_t back) {
    if (vein_test_mode()) return;
    HANDLE thread = CreateThread(NULL, 0, press, (LPVOID)(uintptr_t)(back > 400 ? 400 : back), 0, NULL);
    if (thread) CloseHandle(thread);
}
