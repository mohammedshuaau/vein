// Shortcut recording and synthetic in-process test key presses on Windows.
#include "vein_win.h"

static uint32_t g_recorded;
static HHOOK g_hook;

static LRESULT CALLBACK key_hook_proc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && (wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN)) {
        KBDLLHOOKSTRUCT *k = (KBDLLHOOKSTRUCT *)lp;
        uint32_t vk = k->vkCode;
        if (vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT || vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL
            || vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU || vk == VK_LWIN || vk == VK_RWIN) {
            return CallNextHookEx(g_hook, code, wp, lp);
        }
        // This hears every key of the computer, and those for other programs are none of Vein's. Whoever goes there has stopped recording.
        DWORD front = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &front);
        if (front != GetCurrentProcessId()) { g_recorded = 65535; vein_post(EV_RECORDED); return CallNextHookEx(g_hook, code, wp, lp); }
        uint32_t mods = ((GetAsyncKeyState(VK_CONTROL) & 0x8000) ? 1u : 0u)
                      | ((GetAsyncKeyState(VK_SHIFT) & 0x8000) ? 2u : 0u)
                      | ((GetAsyncKeyState(VK_MENU) & 0x8000) ? 4u : 0u)
                      | (((GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) ? 8u : 0u);
        if (vk == VK_ESCAPE && mods == 0) { g_recorded = 65535; vein_post(EV_RECORDED); return 1; }
        if ((vk == VK_BACK || vk == VK_DELETE) && mods == 0) { g_recorded = 65534; vein_post(EV_RECORDED); return 1; }
        if ((mods & 13u) != 0 || (vk >= VK_F1 && vk <= VK_F12)) {
            g_recorded = vk | (mods << 16);
            vein_post(EV_RECORDED);
            return 1;
        }
    }
    return CallNextHookEx(g_hook, code, wp, lp);
}

void vein_record(uint32_t on) {
    if (g_hook) { UnhookWindowsHookEx(g_hook); g_hook = NULL; }
    if (on) g_hook = SetWindowsHookExW(WH_KEYBOARD_LL, key_hook_proc, GetModuleHandleW(NULL), 0);
}

uint32_t vein_recorded(void) { return g_recorded; }

void vein_press(uint32_t key, uint32_t mods, uint32_t letter) {
    (void)letter;
    if (!g_hook) return;
    g_recorded = key == VK_ESCAPE && !mods ? 65535u : key | (mods << 16);
    vein_post(EV_RECORDED);
}
