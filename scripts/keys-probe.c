// Checks src/platform/keys_ring.h: which keyword the last letters end in, and what is forgotten. Runs on every system.
#include "../src/platform/keys_ring.h"
#include <stdio.h>
#include <stdlib.h>

static int g_bad;
static KeysWords w;
static KeysRing r;

static void check(const char *what, int ok) { printf("%s  %s\n", ok ? "ok" : "NOT", what); if (!ok) g_bad++; }

static void type(const char *text) {
    size_t n = strlen(text), used = 0;
    for (size_t i = 0; i < n; i += used) keys_add(&r, keys_decode((const uint8_t *)text + i, n - i, &used), w.longest);
}

static uint32_t words(const char *lines) { keys_forget(&r); return keys_list(&w, (const uint8_t *)lines, strlen(lines)); }

static int found(const char *want) {
    int32_t at = keys_match(&r, &w);
    if (!want) return at < 0;
    return at >= 0 && w.bytes[at] == strlen(want) && memcmp(w.text + w.at[at], want, w.bytes[at]) == 0;
}

int main(void) {
    check("lines that are no keywords are left out", words("addr\n\nx\n;sig\r\na\tb\n\xff\xfe\nGrüße") == 3 && w.longest == 5);
    type("my addr"); check("a word is found at the start of a word", found("addr"));
    keys_forget(&r); type("addr"); check("and as the first thing", found("addr"));
    keys_forget(&r); type("myaddr"); check("but not inside another", found(NULL));
    keys_forget(&r); type("Übaddr"); check("nor after a letter that is not English", found(NULL));
    keys_forget(&r); type("xxxxxxxxaddr"); check("nor when the letter before is no longer kept", r.count == 5 && found(NULL));
    words("addr"); type("xaddr"); check("nor when exactly the keyword is kept", r.count == 4 && found(NULL));
    keys_forget(&r); type("x-addr"); check("a sign before it is fine there", r.count == 4 && found("addr"));
    keys_forget(&r); type("Addr"); check("capital letters count", found(NULL));
    keys_forget(&r); type("addr "); check("only the very end counts", found(NULL));
    words("addr\n;addr\ndr"); type(";addr"); check("the longest wins", found(";addr"));
    words(";sig"); type("word;sig"); check("one that begins with a sign needs no start of a word", found(";sig"));
    words("Grüße\n→x\n😀😀"); type("\xF0\x9F\x98\x80\xF0\x9F\x98\x80"); check("letters outside the first plane", found("😀😀"));
    keys_forget(&r); type("Grüße"); check("letters of several bytes", found("Grüße"));
    keys_forget(&r); type("Grüß"); check("a part is not enough", found(NULL));
    const uint16_t smile[4] = {0xD83D, 0xDE00, 0xD83D, 0xDE00}, half[2] = {0xD83D, 'a'};
    keys_forget(&r); keys_add16(&r, smile, 4, w.longest); check("the same from UTF-16", r.count == 2 && found("😀😀"));
    keys_add16(&r, half, 2, w.longest); check("half a letter ends what came before", r.count == 1 && r.letter[0] == 'a');
    words("addr"); type("adx"); keys_back(&r); type("dr"); check("a corrected mistake", found("addr"));
    for (int i = 0; i < 9; i++) keys_back(&r);
    check("deleting more than there is", r.count == 0 && found(NULL));
    type("ad\ndr"); check("Return ends what was typed", found(NULL) && r.count == 2);
    KeysRing none; memset(&none, 0, sizeof none);
    keys_forget(&r); check("forgetting leaves nothing", memcmp(&r, &none, sizeof r) == 0);
    char edge[200]; memset(edge, 'a', 48); edge[48] = '\n'; memset(edge + 49, 'b', 49); edge[98] = 0;
    check("48 letters are the most", words(edge) == 1 && w.longest == 48);
    type("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"); check("and are found", keys_match(&r, &w) == 0);
    type("a"); check("never more than 48 are kept", r.count == 48 && found(NULL));
    char wide[193]; for (int i = 0; i < 48; i++) memcpy(wide + i * 4, "😀", 4);
    wide[192] = 0; check("48 letters of 4 bytes", words(wide) == 1); type(wide); check("and they are found", found(wide));
    char *many = malloc(8000); size_t n = 0;
    for (int i = 0; i < 1200; i++) n += (size_t)snprintf(many + n, 8000 - n, "k%04d\n", i);
    check("a thousand at most", keys_list(&w, (const uint8_t *)many, n) == 1000);
    keys_forget(&r); type("k0999"); check("the last of them works", found("k0999"));
    keys_forget(&r); type("k1000"); check("the next is not there", found(NULL));
    free(many);
    check("nothing gives nothing", keys_list(&w, NULL, 5) == 0 && keys_list(&w, (const uint8_t *)"", 0) == 0 && keys_list(&w, (const uint8_t *)"ab", KEYS_TEXT + 1u) == 0);
    type("ab"); check("without keywords nothing is kept", r.count == 0);
    size_t used;
    check("wrong UTF-8", keys_decode((const uint8_t *)"\xC0\xAF", 2, &used) == KEYS_BAD && keys_decode((const uint8_t *)"\xED\xA0\x80", 3, &used) == KEYS_BAD &&
        keys_decode((const uint8_t *)"\xE2\x82", 2, &used) == KEYS_BAD && keys_decode((const uint8_t *)"\xF5\x80\x80\x80", 4, &used) == KEYS_BAD && keys_decode(NULL, 0, &used) == KEYS_BAD && used == 0);
    // Anything at all as text and as keys. The tools that watch memory say the rest.
    srand(7);
    for (int round = 0; round < 3000; round++) {
        uint8_t noise[64]; size_t size = (size_t)rand() % sizeof noise;
        for (size_t i = 0; i < size; i++) noise[i] = (uint8_t)(rand() % 5 ? 'a' + rand() % 3 : rand());
        uint8_t *exact = malloc(size + !size); memcpy(exact, noise, size);
        keys_list(&w, exact, size);
        for (int i = 0; i < 60; i++) { if (rand() % 9 == 0) keys_back(&r); else keys_add(&r, (uint32_t)(rand() % 4 ? 'a' + rand() % 3 : rand()), w.longest); keys_match(&r, &w); }
        free(exact);
    }
    check("random text and keys", 1);
    return g_bad ? 1 : 0;
}
