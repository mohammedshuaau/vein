// OS keychain storage (Win32 Credential Manager) and direct secret clipboard read on Windows.
#include "vein_win.h"
#define VEIN_TEST_KEYS
#include "../test_store.h"
#include <wincred.h>
#include <stdlib.h>
#include <string.h>

static const size_t kSecretMax = 8192;

static WCHAR *make_target(const uint8_t *acct, size_t n) {
    if (!acct || n == 0 || n > 256) return NULL;
    char prefix[300];
    if (n + 6 >= sizeof(prefix)) return NULL;
    memcpy(prefix, "Vein:", 5);
    memcpy(prefix + 5, acct, n);
    prefix[5 + n] = '\0';
    return vein_utf8_to_wide((const uint8_t *)prefix, 5 + n);
}

int32_t vein_secret_set(const uint8_t *acct, size_t acct_n, const uint8_t *val, size_t val_n) {
    if (vein_test_mode()) return test_write(test_lookup(acct, acct_n, 1), val, val_n);
    if (!val || val_n == 0 || val_n > kSecretMax) return 0;
    WCHAR *target = make_target(acct, acct_n);
    if (!target) return 0;
    CREDENTIALW cred;
    memset(&cred, 0, sizeof(cred));
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = target;
    cred.CredentialBlobSize = (DWORD)val_n;
    cred.CredentialBlob = (LPBYTE)val;
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
    BOOL ok = CredWriteW(&cred, 0);
    free(target);
    return ok ? 1 : 0;
}

uint64_t vein_secret_get(const uint8_t *acct, size_t acct_n, uint8_t *out, size_t room) {
    if (vein_test_mode()) return test_read(test_lookup(acct, acct_n, 0), out, room);
    WCHAR *target = make_target(acct, acct_n);
    if (!target) return 0;
    PCREDENTIALW pcred = NULL;
    if (!CredReadW(target, CRED_TYPE_GENERIC, 0, &pcred) || !pcred) { free(target); return 0; }
    size_t len = pcred->CredentialBlobSize;
    if (out && room >= len && len > 0 && pcred->CredentialBlob) memcpy(out, pcred->CredentialBlob, len);
    if (pcred->CredentialBlob && len > 0) SecureZeroMemory(pcred->CredentialBlob, len);
    CredFree(pcred);
    free(target);
    return (uint64_t)len;
}

int32_t vein_secret_status(const uint8_t *acct, size_t acct_n) {
    if (vein_test_mode()) return test_read(test_lookup(acct, acct_n, 0), NULL, 0) > 0;
    WCHAR *target = make_target(acct, acct_n);
    if (!target) return -1;
    PCREDENTIALW cred = NULL;
    BOOL ok = CredReadW(target, CRED_TYPE_GENERIC, 0, &cred);
    DWORD error = GetLastError();
    free(target);
    if (!ok || !cred) return error == ERROR_NOT_FOUND ? 0 : -1;
    if (cred->CredentialBlob) SecureZeroMemory(cred->CredentialBlob, cred->CredentialBlobSize);
    CredFree(cred);
    return 1;
}

int32_t vein_secret_missing(const uint8_t *acct, size_t acct_n) { return vein_secret_status(acct, acct_n) == 0; }

int32_t vein_secret_del(const uint8_t *acct, size_t acct_n) {
    if (vein_test_mode()) { TestEntry *e = test_lookup(acct, acct_n, 0); if (e) memset(e, 0, sizeof(*e)); return 1; }
    WCHAR *target = make_target(acct, acct_n);
    if (!target) return 0;
    BOOL ok = CredDeleteW(target, CRED_TYPE_GENERIC, 0);
    DWORD err = GetLastError();
    free(target);
    return (ok || err == ERROR_NOT_FOUND) ? 1 : 0;
}

uint64_t vein_clip_read_secret(uint8_t *out, size_t room) {
    if (vein_test_mode()) return test_read(&test_board, out, room);
    if (!vein_open_clipboard_to_read(20)) return 0;
    uint64_t len = 0;
    if (IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        HANDLE h = GetClipboardData(CF_UNICODETEXT);
        WCHAR *w = h ? (WCHAR *)GlobalLock(h) : NULL;
        if (w) {
            // Another program made this, so the zero at its end is not taken for granted.
            int letters = (int)wcsnlen(w, GlobalSize(h) / sizeof(WCHAR) < kSecretMax + 1 ? GlobalSize(h) / sizeof(WCHAR) : kSecretMax + 1);
            int need = letters > 0 ? WideCharToMultiByte(CP_UTF8, 0, w, letters, NULL, 0, NULL, NULL) : 0;
            if (need > 0 && (size_t)need <= kSecretMax) {
                len = (uint64_t)need;
                if (out && room >= (size_t)len) {
                    char *tmp = (char *)malloc((size_t)need);
                    if (tmp) {
                        WideCharToMultiByte(CP_UTF8, 0, w, letters, tmp, need, NULL, NULL);
                        memcpy(out, tmp, (size_t)len);
                        SecureZeroMemory(tmp, (size_t)need);
                        free(tmp);
                    }
                }
            }
            GlobalUnlock(h);
        }
    }
    vein_close_clipboard();
    return len;
}
