// What Windows has no public way for, or does not need. The interface offers none of it here.
#include "vein_win.h"

// No browser tells other programs its addresses without an add-on of its own.
uint64_t vein_browser_tabs(const uint8_t *path, size_t n, uint8_t *out, uint64_t room) { (void)path; (void)n; (void)out; (void)room; return 0; }
// Programs take their shortcuts themselves.
int32_t vein_desk_shortcut(const uint8_t *keys, size_t n) { (void)keys; (void)n; return -2; }
