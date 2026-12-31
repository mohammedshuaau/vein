// The last letters that were typed, and whether they end in a keyword. Shared by the systems, so it knows nothing of any of them and asks for no memory.
#pragma once
#include <stdint.h>
#include <string.h>

enum { KEYS_LETTERS = 48, KEYS_WORDS = 1000, KEYS_WORD_BYTES = KEYS_LETTERS * 4, KEYS_TEXT = KEYS_WORDS * (KEYS_WORD_BYTES + 2) };
#define KEYS_BAD 0xFFFFFFFFu

// `text` stays with the caller and has to live as long as this.
typedef struct { const uint8_t *text; uint32_t count, longest; uint32_t at[KEYS_WORDS]; uint8_t bytes[KEYS_WORDS], letters[KEYS_WORDS]; } KeysWords;
// `inside`: the letter that was dropped before the first one here belongs to a word.
typedef struct { uint32_t letter[KEYS_LETTERS]; uint32_t count, inside; } KeysRing;

// An ordinary memset of memory that is not read again may be left out by the compiler.
static inline void keys_wipe(void *what, size_t n) {
    volatile uint8_t *p = (volatile uint8_t *)what;
    while (p && n--) *p++ = 0;
}

static inline void keys_forget(KeysRing *r) { keys_wipe(r, sizeof *r); }

// One letter of UTF-8. `used` is at least 1 when there is something to read.
static inline uint32_t keys_decode(const uint8_t *s, size_t n, size_t *used) {
    static const uint32_t least[5] = {0, 0, 0x80, 0x800, 0x10000};
    *used = n ? 1 : 0;
    if (!n) return KEYS_BAD;
    if (s[0] < 0x80) return s[0];
    size_t len = s[0] >= 0xF0 && s[0] < 0xF8 ? 4 : s[0] >= 0xE0 ? 3 : s[0] >= 0xC0 ? 2 : 0;
    if (!len || len > n || s[0] >= 0xF8) return KEYS_BAD;
    uint32_t c = s[0] & (0xFFu >> (len + 1));
    for (size_t i = 1; i < len; i++) {
        if ((s[i] & 0xC0) != 0x80) return KEYS_BAD;
        c = c << 6 | (s[i] & 0x3Fu);
    }
    if (c < least[len] || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000)) return KEYS_BAD;
    *used = len;
    return c;
}

static inline size_t keys_encode(uint32_t c, uint8_t out[4]) {
    if (c < 0x80) { out[0] = (uint8_t)c; return 1; }
    if (c < 0x800) { out[0] = (uint8_t)(0xC0 | c >> 6); out[1] = (uint8_t)(0x80 | (c & 63)); return 2; }
    if (c < 0x10000) { out[0] = (uint8_t)(0xE0 | c >> 12); out[1] = (uint8_t)(0x80 | (c >> 6 & 63)); out[2] = (uint8_t)(0x80 | (c & 63)); return 3; }
    out[0] = (uint8_t)(0xF0 | c >> 18); out[1] = (uint8_t)(0x80 | (c >> 12 & 63)); out[2] = (uint8_t)(0x80 | (c >> 6 & 63)); out[3] = (uint8_t)(0x80 | (c & 63));
    return 4;
}

static inline int keys_control(uint32_t c) { return c < 0x20 || (c >= 0x7F && c < 0xA0) || c > 0x10FFFF; }

// Whether a letter or digit belongs to a word. Beyond ASCII everything does but signs, punctuation and pictures.
static inline int keys_in_word(uint32_t c) {
    if (c < 0x80) return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
    if (c < 0xC0) return c == 0xAA || c == 0xB5 || c == 0xBA;
    return c != 0xD7 && c != 0xF7 && !(c >= 0x2000 && c < 0x2C00) && !(c >= 0x3000 && c < 0x3040) && !(c >= 0xE000 && c < 0xF900) && !(c >= 0xFF00 && c < 0xFF10) &&
           !(c >= 0x1F000 && c < 0x20000) && c <= 0x10FFFF;
}

// Takes the keywords from lines of text. A line that is no keyword (too short, too long, not UTF-8, with control characters) is left out. Returns how many there are.
static inline uint32_t keys_list(KeysWords *w, const uint8_t *text, size_t n) {
    memset(w, 0, sizeof *w);
    w->text = text;
    if (!text || n > KEYS_TEXT) return 0;
    for (size_t from = 0; from < n && w->count < KEYS_WORDS;) {
        size_t to = from, letters = 0, used = 0;
        while (to < n && text[to] != '\n') to++;
        size_t end = to > from && text[to - 1] == '\r' ? to - 1 : to;
        int good = end - from <= KEYS_WORD_BYTES;
        for (size_t i = from; good && i < end; i += used, letters++) good = !keys_control(keys_decode(text + i, end - i, &used));
        if (good && letters >= 2 && letters <= KEYS_LETTERS) {
            w->at[w->count] = (uint32_t)from;
            w->bytes[w->count] = (uint8_t)(end - from);
            w->letters[w->count++] = (uint8_t)letters;
            if (letters > w->longest) w->longest = (uint32_t)letters;
        }
        from = to + 1;
    }
    return w->count;
}

// Adds a letter and keeps at most `keep`. A control character ends what was typed before.
static inline void keys_add(KeysRing *r, uint32_t c, uint32_t keep) {
    if (keep > KEYS_LETTERS) keep = KEYS_LETTERS;
    if (keys_control(c) || keep == 0) { keys_forget(r); return; }
    while (r->count >= keep) {
        r->inside = (uint32_t)keys_in_word(r->letter[0]);
        memmove(r->letter, r->letter + 1, (r->count - 1) * sizeof r->letter[0]);
        r->letter[--r->count] = 0;
    }
    r->letter[r->count++] = c;
}

// The same for what a key gives in UTF-16.
static inline void keys_add16(KeysRing *r, const uint16_t *s, size_t n, uint32_t keep) {
    for (size_t i = 0; i < n; i++) {
        uint32_t c = s[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < n && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000) c = 0x10000 + ((c - 0xD800) << 10) + (s[++i] - 0xDC00u);
        else if (c >= 0xD800 && c < 0xE000) c = KEYS_BAD;
        keys_add(r, c, keep);
    }
}

// The key that deletes backwards. Beyond what is kept nothing is known.
static inline void keys_back(KeysRing *r) {
    if (r->count > 0) r->letter[--r->count] = 0;
    else keys_forget(r);
}

// The number of the longest keyword that what was typed ends in, or -1. One that begins like a word has to stand at the start of one.
static inline int32_t keys_match(const KeysRing *r, const KeysWords *w) {
    uint8_t typed[KEYS_WORD_BYTES];
    size_t n = 0;
    int32_t best = -1;
    for (uint32_t i = 0; i < r->count && i < KEYS_LETTERS; i++) n += keys_encode(r->letter[i], typed + n);
    for (uint32_t i = 0; i < w->count; i++) {
        const uint8_t *word = w->text + w->at[i];
        uint32_t letters = w->letters[i];
        if (letters > r->count || w->bytes[i] > n || (best >= 0 && letters <= w->letters[best]) || memcmp(typed + n - w->bytes[i], word, w->bytes[i]) != 0) continue;
        uint32_t first = r->count - letters;
        int before = first > 0 ? keys_in_word(r->letter[first - 1]) : (int)r->inside;
        if (before && keys_in_word(r->letter[first])) continue;
        best = (int32_t)i;
    }
    keys_wipe(typed, sizeof typed);
    return best;
}
