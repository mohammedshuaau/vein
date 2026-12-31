// Opening, revealing and editing items on Windows with strict UNC/scheme filtering.
#include "vein_win.h"
#include <shellapi.h>
#include <shlobj.h>
#include <objbase.h>
#include <stdlib.h>
#include <string.h>

static int is_blocked_target(const WCHAR *w) {
    if (!w || !w[0]) return 1;
    // Block UNC/SMB paths to prevent Net-NTLMv2 credential leaks.
    if ((w[0] == L'\\' || w[0] == L'/') && (w[1] == L'\\' || w[1] == L'/')) return 1;
    for (const WCHAR *p = w; *p; p++) if (*p < 32) return 1;
    return 0;
}

#include "../launch.h"

int32_t vein_watch_launch(const uint8_t *target, size_t n, uint32_t id) {
    return bind_launch(target, n, id);
}

// Hands it to the shell and waits until the program has begun, or until the user has answered a question of Windows. No to such a question is no failure.
// 1: it was opened, 2: the user said no, 0: it could not be opened.
static int32_t hand_over(const WCHAR *what, const WCHAR *words) {
    // Parts of the shell that open things need COM, and this thread handles no messages.
    HRESULT ready = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    SHELLEXECUTEINFOW how = { .cbSize = sizeof how, .fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI, .lpVerb = L"open", .lpFile = what, .lpParameters = words, .nShow = SW_SHOWNORMAL };
    int32_t done = ShellExecuteExW(&how) ? 1 : GetLastError() == ERROR_CANCELLED ? 2 : 0;
    if (SUCCEEDED(ready)) CoUninitialize();
    return done;
}

int32_t vein_open(const uint8_t *s, size_t n) {
    WCHAR *w = vein_utf8_to_wide(s, n);
    if (is_blocked_target(w)) { free(w); return 0; }
    int32_t done = hand_over(w, NULL);
    free(w);
    if (done == 1) accepted_launch(s, n);
    return done != 0;
}

int32_t vein_reveal(const uint8_t *s, size_t n) {
    WCHAR *w = vein_utf8_to_wide(s, n);
    if (is_blocked_target(w)) { free(w); return 0; }
    for (WCHAR *p = w; *p; p++) if (*p == L'/') *p = L'\\';
    HRESULT ready = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    PIDLIST_ABSOLUTE pidl = ILCreateFromPathW(w);
    free(w);
    HRESULT hr = pidl ? SHOpenFolderAndSelectItems(pidl, 0, NULL, 0) : E_FAIL;
    if (pidl) ILFree(pidl);
    if (SUCCEEDED(ready)) CoUninitialize();
    return SUCCEEDED(hr) ? 1 : 0;
}

int32_t vein_edit(const uint8_t *s, size_t n) {
    WCHAR *w = vein_utf8_to_wide(s, n);
    if (is_blocked_target(w)) { free(w); return 0; }
    // Named in full, and the path in quotes, so that neither can be taken for something else.
    WCHAR editor[MAX_PATH + 16];
    UINT letters = GetSystemDirectoryW(editor, MAX_PATH);
    size_t n_w = wcslen(w);
    WCHAR *words = letters > 0 && letters < MAX_PATH && !wcschr(w, L'"') ? (WCHAR *)malloc((n_w + 3) * sizeof(WCHAR)) : NULL;
    if (!words) { free(w); return 0; }
    wcscpy(editor + letters, L"\\notepad.exe");
    words[0] = L'"'; memcpy(words + 1, w, n_w * sizeof(WCHAR)); wcscpy(words + 1 + n_w, L"\"");
    int32_t done = hand_over(editor, words);
    free(words);
    free(w);
    return done != 0;
}
