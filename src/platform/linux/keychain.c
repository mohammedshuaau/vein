// OS keychain storage (Secret Service via secret-tool on stdin, zero shell) on Linux. A secret is read from the clipboard in clipboard.c.
#include "vein_linux.h"
#define VEIN_TEST_KEYS
#include "../test_store.h"
#include <stdlib.h>
#include <string.h>

enum { kSecretMax = 8192 };
// The desktop can ask for the password of the keychain, and that takes a person a while.
enum { PATIENCE_MS = 120000 };

static int copy_acct(const uint8_t *acct, size_t n, char *buf, size_t cap) {
    if (!acct || n == 0 || n >= cap) return 0;
    for (size_t i = 0; i < n; i++) {
        if (acct[i] < 32 || acct[i] == 127) return 0;
    }
    memcpy(buf, acct, n);
    buf[n] = '\0';
    return 1;
}

int32_t vein_secret_set(const uint8_t *acct, size_t acct_n, const uint8_t *val, size_t val_n) {
    if (vein_test_mode()) return test_write(test_lookup(acct, acct_n, 1), val, val_n);
    char account[257];
    if (!copy_acct(acct, acct_n, account, sizeof(account)) || !val || val_n == 0 || val_n > kSecretMax) return 0;
    char *argv[] = { "secret-tool", "store", "--label=Vein", "service", "app.vein.launcher", "account", account, NULL };
    Ask a = { .input = val, .sent = val_n, .limit_ms = PATIENCE_MS };
    return vein_ask(argv, &a) == 0;
}

uint64_t vein_secret_get(const uint8_t *acct, size_t acct_n, uint8_t *out, size_t room) {
    if (vein_test_mode()) return test_read(test_lookup(acct, acct_n, 0), out, room);
    char account[257];
    if (!copy_acct(acct, acct_n, account, sizeof(account))) return 0;
    char *argv[] = { "secret-tool", "lookup", "service", "app.vein.launcher", "account", account, NULL };
    char said[kSecretMax + 2];
    // Vein's window can be waiting for this one, so it is given less time.
    Ask a = { .out = said, .room = sizeof said, .limit_ms = PATIENCE_MS / 4 };
    size_t n = vein_ask(argv, &a) == 0 ? a.got : 0;
    while (n > 0 && (said[n - 1] == '\n' || said[n - 1] == '\r')) n--;
    if (out && room >= n && n > 0) memcpy(out, said, n);
    explicit_bzero(said, sizeof said);
    return n;
}

int32_t vein_secret_status(const uint8_t *acct, size_t acct_n) {
    if (vein_test_mode()) return test_read(test_lookup(acct, acct_n, 0), NULL, 0) > 0;
    // A lookup can launch the desktop unlock dialog. Do not probe a locked collection on startup.
    return -1;
}

// Whether the keychain that new secrets go into is open. A locked one gives nothing back for a secret that is there: GNOME's tells that it exists,
// KeePassXC does not.
static int is_open(void) {
    char said[200];
    char *argv[] = { "dbus-send", "--session", "--print-reply=literal", "--reply-timeout=4000", "--dest=org.freedesktop.secrets", "/org/freedesktop/secrets/aliases/default",
        "org.freedesktop.DBus.Properties.Get", "string:org.freedesktop.Secret.Collection", "string:Locked", NULL };
    Ask a = { .out = said, .room = sizeof said, .limit_ms = 5000 };
    return vein_ask(argv, &a) == 0 && strstr(said, "boolean false") != NULL;
}

// Looking for a secret also finds one that is locked in most keychains, while reading it gives nothing for both. Both have to say so before a key may be made
// that would take the place of an old one.
int32_t vein_secret_missing(const uint8_t *acct, size_t acct_n) {
    if (vein_test_mode()) return test_read(test_lookup(acct, acct_n, 0), NULL, 0) == 0;
    char account[257], said[64];
    if (!copy_acct(acct, acct_n, account, sizeof(account))) return 0;
    char *argv[] = { "secret-tool", "search", "--all", "service", "app.vein.launcher", "account", account, NULL };
    Ask a = { .out = said, .room = sizeof said, .limit_ms = 10000 };
    int code = vein_ask(argv, &a);
    explicit_bzero(said, sizeof said);
    return code == 0 && a.got == 0 && !a.complained && is_open();
}

int32_t vein_secret_del(const uint8_t *acct, size_t acct_n) {
    if (vein_test_mode()) { TestEntry *e = test_lookup(acct, acct_n, 0); if (e) memset(e, 0, sizeof(*e)); return 1; }
    char account[257];
    if (!copy_acct(acct, acct_n, account, sizeof(account))) return 0;
    char *argv[] = { "secret-tool", "clear", "service", "app.vein.launcher", "account", account, NULL };
    Ask a = { .limit_ms = PATIENCE_MS };
    int code = vein_ask(argv, &a);
    // Without this program nothing was ever kept.
    return code == 127 || (code == 0 && vein_secret_missing(acct, acct_n));
}
