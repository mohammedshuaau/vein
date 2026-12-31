// Keywords that are typed in other apps. Wayland shows no program the keys that are meant for another. X11 would, but it does not tell when they go into a
// field for a password, and what is typed there must never be read.
#include "vein_linux.h"

int32_t vein_expand_watch(const uint8_t *words, size_t n, uint32_t ask) { (void)words; (void)n; (void)ask; return -2; }

// Nothing is ever found, because nothing is watched.
uint64_t vein_expand_found(uint8_t *out, uint64_t room) { (void)out; (void)room; return 0; }

// Wayland takes no key presses from a program either, and without a keyword there is nothing to take back.
int32_t vein_erase(uint32_t count) { (void)count; return -2; }
