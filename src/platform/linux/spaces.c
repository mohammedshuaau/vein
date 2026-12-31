// Saving what is open is not possible here yet: Wayland tells no app about the windows of others, and an app has no path to open again.
#include "vein_linux.h"

uint64_t vein_list_setup(uint8_t *out, uint64_t cap) { (void)out; (void)cap; return 0; }

int32_t vein_quit_setup(const uint8_t *path, uint64_t path_len) { (void)path; (void)path_len; return -2; }

int32_t vein_place_setup(const uint8_t *path, uint64_t path_len, const uint8_t *display, uint64_t display_len, uint32_t begins, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    (void)path; (void)path_len; (void)display; (void)display_len; (void)begins; (void)x; (void)y; (void)w; (void)h;
    return -2;
}
