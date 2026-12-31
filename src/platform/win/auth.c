// Windows user authentication prompt (SAFE-07). The prompt only collects a password, so Windows is then asked whether it is right.
#include "vein_win.h"
#include <objbase.h>
#include <stdlib.h>

typedef struct {
    DWORD cbSize;
    HWND hwndParent;
    PCWSTR pszMessageText;
    PCWSTR pszCaptionText;
    HBITMAP hbmBanner;
} VEIN_CREDUI_INFOW;

typedef DWORD (WINAPI *CredUIPromptFn)(
    VEIN_CREDUI_INFOW *, DWORD, ULONG *, LPCVOID, ULONG, LPVOID *, ULONG *, BOOL *, DWORD);
typedef BOOL (WINAPI *CredUnpackFn)(DWORD, PVOID, DWORD, LPWSTR, DWORD *, LPWSTR, DWORD *, LPWSTR, DWORD *);

#define VEIN_CRED_PACK_PROTECTED 0x1

// Whether `token` belongs to the person who runs Vein. Another account's password must not open anything here.
static int is_same_user(HANDLE token) {
    BYTE mine[256], theirs[256];
    DWORD n = 0;
    HANDLE self = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &self)) return 0;
    int same = GetTokenInformation(self, TokenUser, mine, sizeof(mine), &n) && GetTokenInformation(token, TokenUser, theirs, sizeof(theirs), &n)
        && EqualSid(((TOKEN_USER *)mine)->User.Sid, ((TOKEN_USER *)theirs)->User.Sid);
    CloseHandle(self);
    return same;
}

static int password_is_right(HMODULE credui, void *blob, ULONG size) {
    CredUnpackFn unpack = (CredUnpackFn)(void *)GetProcAddress(credui, "CredUnPackAuthenticationBufferW");
    WCHAR user[514] = {0}, domain[338] = {0}, pass[257] = {0};
    DWORD un = 514, dn = 338, pn = 257;
    int right = 0;
    if (unpack && unpack(VEIN_CRED_PACK_PROTECTED, blob, size, user, &un, domain, &dn, pass, &pn)) {
        // The name can arrive as DOMAIN\\name in one piece.
        WCHAR *name = user, *place = domain[0] ? domain : NULL, *cut = wcschr(user, L'\\');
        if (cut) { *cut = 0; place = user; name = cut + 1; }
        HANDLE token = NULL;
        if (LogonUserW(name, place, pass, LOGON32_LOGON_INTERACTIVE, LOGON32_PROVIDER_DEFAULT, &token)) {
            right = is_same_user(token);
            CloseHandle(token);
        }
    }
    SecureZeroMemory(pass, sizeof(pass));
    return right;
}

int32_t vein_authenticate(const uint8_t *reason, size_t len) {
    // Only from the folder of Windows itself: this one sees the password.
    HMODULE mod = LoadLibraryExW(L"credui.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!mod) return 0;
    CredUIPromptFn fn = (CredUIPromptFn)(void *)GetProcAddress(mod, "CredUIPromptForWindowsCredentialsW");
    if (!fn) { FreeLibrary(mod); return 0; }
    WCHAR *wmsg = (reason && len > 0) ? vein_utf8_to_wide(reason, len) : NULL;
    VEIN_CREDUI_INFOW info = { sizeof(VEIN_CREDUI_INFOW), vein_panel_hwnd(), wmsg ? wmsg : L"Confirm sensitive action in Vein", L"Vein Security", NULL };
    ULONG pkg = 0;
    LPVOID out_buf = NULL;
    ULONG out_sz = 0;
    BOOL save = FALSE;
    DWORD rc = fn(&info, 0, &pkg, NULL, 0, &out_buf, &out_sz, &save, 0x1);
    int right = rc == ERROR_SUCCESS && out_buf && password_is_right(mod, out_buf, out_sz);
    if (out_buf) { SecureZeroMemory(out_buf, out_sz); CoTaskMemFree(out_buf); }
    if (wmsg) free(wmsg);
    FreeLibrary(mod);
    return right ? 1 : 0;
}
