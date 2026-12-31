// The last letters somebody typed, and whether they end with a keyword. Knows nothing of Windows, so it is tested on its own.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// A letter outside the first 65536, such as an emoji, takes two units.
enum { WORDS_MOST = 1000, WORD_LETTERS_LEAST = 2, WORD_LETTERS_MOST = 48, WORD_UNITS = WORD_LETTERS_MOST * 2 };

typedef struct { uint16_t units[WORD_UNITS]; uint16_t len; } ExpandWord;
typedef struct { ExpandWord *words; int count, longest; } ExpandWords;
// `after_letter`: whether what stood before the kept units is part of a word.
typedef struct { uint16_t units[WORD_UNITS]; int len, after_letter; } ExpandRing;

static int expand_is_high(uint16_t u) { return u >= 0xD800 && u < 0xDC00; }
static int expand_is_low(uint16_t u) { return u >= 0xDC00 && u < 0xE000; }

// Letters and digits. Beyond ASCII everything counts but spaces and signs, which is right for every alphabet.
static int expand_in_word(uint16_t u) {
    if (u < 128) return (u >= '0' && u <= '9') || (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') || u == '_';
    return !(u < 0xC0 && u != 0xAA && u != 0xB5 && u != 0xBA) && u != 0xD7 && u != 0xF7 && !(u >= 0x2000 && u < 0x2C00) && !(u >= 0x3000 && u < 0x3005) && !(u >= 0xD800 && u < 0xF900) && !(u >= 0xFE00 && u < 0xFE70);
}

// One line of UTF-8. 0 when it is not valid, too short or too long.
static int expand_read_word(const uint8_t *s, size_t n, ExpandWord *w) {
    int letters = 0;
    w->len = 0;
    for (size_t i = 0; i < n;) {
        uint32_t c = s[i];
        int more = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1;
        if (more < 0 || c < 32 || i + (size_t)more >= n) return 0;
        if (more) c &= 0x3Fu >> more;
        for (int k = 1; k <= more; k++) { if ((s[i + (size_t)k] & 0xC0) != 0x80) return 0; c = c << 6 | (s[i + (size_t)k] & 0x3F); }
        if ((more == 2 && c < 0x800) || (more == 3 && (c < 0x10000 || c > 0x10FFFF)) || (c >= 0xD800 && c < 0xE000) || ++letters > WORD_LETTERS_MOST) return 0;
        if (c >= 0x10000) { w->units[w->len++] = (uint16_t)(0xD800 + ((c - 0x10000) >> 10)); c = 0xDC00 + ((c - 0x10000) & 0x3FF); }
        w->units[w->len++] = (uint16_t)c;
        i += (size_t)more + 1;
    }
    return letters >= WORD_LETTERS_LEAST;
}

static int expand_longer_first(const void *a, const void *b) { return (int)((const ExpandWord *)b)->len - (int)((const ExpandWord *)a)->len; }

// One keyword a line. The longest come first, so the first that fits is the longest. 0 when there is no memory.
static int expand_read_words(const uint8_t *s, size_t n, ExpandWords *all) {
    all->count = all->longest = 0;
    all->words = calloc(WORDS_MOST, sizeof *all->words);
    if (!all->words) return 0;
    for (size_t at = 0; at < n && all->count < WORDS_MOST;) {
        const uint8_t *end = memchr(s + at, '\n', n - at);
        size_t len = end ? (size_t)(end - s) - at : n - at, line = len;
        if (line && s[at + line - 1] == '\r') line--;
        if (expand_read_word(s + at, line, &all->words[all->count])) all->count++;
        at += len + 1;
    }
    qsort(all->words, (size_t)all->count, sizeof *all->words, expand_longer_first);
    if (all->count) all->longest = all->words[0].len;
    return 1;
}

// Written so that the compiler cannot leave it out as useless.
static void expand_forget(ExpandRing *r) {
    volatile uint8_t *p = (volatile uint8_t *)r;
    for (size_t i = 0; i < sizeof *r; i++) p[i] = 0;
}

// Keeps `most` units and no more.
static void expand_add(ExpandRing *r, uint16_t unit, int most) {
    if (most <= 0) return;
    if (r->len >= most) {
        int gone = r->len - most + 1;
        r->after_letter = expand_in_word(r->units[gone - 1]);
        memmove(r->units, r->units + gone, (size_t)(r->len - gone) * sizeof *r->units);
        r->len -= gone;
    }
    r->units[r->len++] = unit;
}

// Backspace. When nothing is left, what stands before is not known.
static void expand_back(ExpandRing *r) {
    if (r->len == 0) return;
    int both = r->len > 1 && expand_is_low(r->units[r->len - 1]) && expand_is_high(r->units[r->len - 2]);
    r->len -= both ? 2 : 1;
    for (int i = 0; i < 1 + both; i++) r->units[r->len + i] = 0;
}

// Whether a keyword may begin at this place: one that begins with a letter only where a word begins.
static int expand_may_begin(const ExpandRing *r, int at, const ExpandWord *w) {
    if (!expand_in_word(w->units[0])) return 1;
    return at > 0 ? !expand_in_word(r->units[at - 1]) : !r->after_letter;
}

// The number of the longest keyword that was typed to its end, or -1.
static int expand_match(const ExpandRing *r, const ExpandWords *all) {
    for (int i = 0; i < all->count; i++) {
        const ExpandWord *w = &all->words[i];
        int at = r->len - w->len;
        if (at >= 0 && r->units[r->len - 1] == w->units[w->len - 1] && !memcmp(r->units + at, w->units, w->len * sizeof *w->units) && expand_may_begin(r, at, w)) return i;
    }
    return -1;
}

// Whether a keyword is typed in part.
static int expand_half(const ExpandRing *r, const ExpandWords *all) {
    for (int i = 0; i < all->count; i++) {
        const ExpandWord *w = &all->words[i];
        for (int len = r->len < w->len - 1 ? r->len : w->len - 1; len > 0; len--) {
            int at = r->len - len;
            if (r->units[at] == w->units[0] && !memcmp(r->units + at, w->units, (size_t)len * sizeof *w->units) && expand_may_begin(r, at, w)) return 1;
        }
    }
    return 0;
}
