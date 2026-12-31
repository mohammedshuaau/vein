// Which letter a key writes, and whether the field that gets it hides what is typed.
#define COBJMACROS
#include "expand.h"
#include <initguid.h>
#include <objbase.h>
#include <shlwapi.h>
#include <uiautomationclient.h>

// Milliseconds. An app that hangs must not hold this up.
enum { ANSWER = 500, AGAIN = 150, TRIES = 4 };

static IUIAutomation2 *g_asker;
static int g_com;

void vein_field_begin(void) { g_com = SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED)); }

void vein_field_end(void) {
    if (g_asker) IUIAutomation2_Release(g_asker);
    g_asker = NULL;
    if (g_com) CoUninitialize();
}

static int is_kind(HWND w, const WCHAR *part) {
    WCHAR kind[128] = L"";
    return w && GetClassNameW(w, kind, ARRAYSIZE(kind)) && StrStrIW(kind, part);
}

int vein_hides_letters(HWND focus) { return is_kind(focus, L"edit") && (GetWindowLongPtrW(focus, GWL_STYLE) & ES_PASSWORD); }

// 1 a password, 0 not, -1 no answer. `whole`: only a page or window was named, not the field in it.
static int ask_focus(int *whole) {
    IUIAutomationElement *element = NULL;
    BOOL secret = FALSE;
    CONTROLTYPEID kind = 0;
    int said = -1;
    if (FAILED(IUIAutomation2_GetFocusedElement(g_asker, &element)) || !element) return -1;
    if (SUCCEEDED(IUIAutomationElement_get_CurrentIsPassword(element, &secret)) && SUCCEEDED(IUIAutomationElement_get_CurrentControlType(element, &kind))) said = secret != 0;
    *whole = kind == UIA_PaneControlTypeId || kind == UIA_WindowControlTypeId || kind == UIA_DocumentControlTypeId;
    IUIAutomationElement_Release(element);
    return said;
}

int vein_is_secret_field(HWND focus) {
    if (vein_hides_letters(focus)) return 1;
    if (!g_asker) {
        // Loaded with the first keyword and not before.
        if (FAILED(CoCreateInstance(&CLSID_CUIAutomation8, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation2, (void **)&g_asker))) { g_asker = NULL; return 1; }
        IUIAutomation2_put_ConnectionTimeout(g_asker, ANSWER);
        IUIAutomation2_put_TransactionTimeout(g_asker, ANSWER);
    }
    int whole = 0, said = ask_focus(&whole);
    // Browsers of the Chrome family describe their pages only after somebody asked for the first time.
    if (is_kind(focus, L"Chrome_")) for (int i = 1; i < TRIES && said == 0 && whole; i++) { Sleep(AGAIN); said = ask_focus(&whole); }
    return said != 0;
}

// The accents that keys give as a letter of their own, and the form that joins the letter before it.
static WCHAR joined(WCHAR accent, WCHAR letter) {
    static const WCHAR pairs[][2] = { { L'`', 0x300 }, { 0xB4, 0x301 }, { L'\'', 0x301 }, { L'^', 0x302 }, { L'~', 0x303 }, { 0xA8, 0x308 }, { L'"', 0x308 }, { 0xB0, 0x30A }, { 0x2C7, 0x30C }, { 0xB8, 0x327 } };
    for (size_t i = 0; i < ARRAYSIZE(pairs); i++) {
        if (pairs[i][0] != accent) continue;
        WCHAR two[2] = { letter, pairs[i][1] }, one[4];
        if (FoldStringW(MAP_PRECOMPOSED, two, 2, one, 4) == 1) return one[0];
    }
    return 0;
}

int vein_after_accent(WCHAR accent, WCHAR *out, int n) {
    if (n < 1 || out[0] < 32) return n;
    if (out[0] == L' ') { out[0] = accent; return 1; }
    WCHAR one = n == 1 ? joined(accent, out[0]) : 0;
    if (one) { out[0] = one; return 1; }
    for (int i = n; i > 0; i--) out[i] = out[i - 1];
    out[0] = accent;
    return n + 1;
}

int vein_letters_of(DWORD vk, DWORD scan, int shift, int ctrl, int alt, int caps, HWND focus, WCHAR *dead, WCHAR *out, int room) {
    BYTE keys[256] = { 0 };
    if (shift) keys[VK_SHIFT] = 0x80;
    if (ctrl) keys[VK_CONTROL] = 0x80;
    if (alt) keys[VK_MENU] = 0x80;
    if (caps) keys[VK_CAPITAL] = 1;
    // 4: the accent that waits in the app itself is left alone.
    int n = ToUnicodeEx(vk, scan, keys, out, room - 1, 4, GetKeyboardLayout(GetWindowThreadProcessId(focus, NULL)));
    WCHAR before = *dead;
    *dead = 0;
    if (n < 0 && !before) { *dead = out[0]; return 0; }
    if (n < 0) n = 1;
    if (n > room - 1) n = room - 1;
    return before ? vein_after_accent(before, out, n) : n;
}
