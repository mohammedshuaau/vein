// In-process substitutes for desktop tests. Never fall through to a real credential or clipboard.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static int vein_test_mode(void) {
    const char *board = getenv("VEIN_PASTEBOARD"), *keys = getenv("VEIN_KEYCHAIN");
    return (board && *board) || (keys && !strcmp(keys, "memory"));
}

#ifdef VEIN_TEST_KEYS
typedef struct { uint8_t name[256], value[8192]; size_t n, len; } TestEntry;
static TestEntry test_entries[16], test_board;

static TestEntry *test_lookup(const uint8_t *name, size_t n, int create) {
    TestEntry *empty = NULL;
    if (!name || !n || n > sizeof(test_entries[0].name)) return NULL;
    for (size_t i = 0; i < sizeof(test_entries) / sizeof(*test_entries); ++i) {
        TestEntry *e = &test_entries[i];
        if (e->n == n && !memcmp(e->name, name, n)) return e;
        if (!e->n) empty = e;
    }
    if (!create || !empty) return NULL;
    memcpy(empty->name, name, n);
    empty->n = n;
    return empty;
}

static int test_write(TestEntry *e, const uint8_t *data, size_t len) {
    if (!e || !data || !len || len > sizeof(e->value)) return 0;
    memset(e->value, 0, sizeof(e->value));
    memcpy(e->value, data, len);
    e->len = len;
    return 1;
}

static uint64_t test_read(TestEntry *e, uint8_t *out, size_t room) {
    if (!e) return 0;
    if (out && room >= e->len) memcpy(out, e->value, e->len);
    return e->len;
}

int32_t vein_test_copy(const uint8_t *s, size_t n) { return test_write(&test_board, s, n); }
uint64_t vein_test_board(uint8_t *out, size_t room) { return test_read(&test_board, out, room); }
#else
int32_t vein_test_copy(const uint8_t *s, size_t n);
uint64_t vein_test_board(uint8_t *out, size_t room);
#endif
