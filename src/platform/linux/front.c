// Which app is in front. Wayland tells no program, and under X11 this is not built yet, so Vein does not offer it here.
#include "vein_linux.h"

int32_t vein_watch_front(uint32_t on) { return on ? 0 : 1; }

uint64_t vein_front_take(uint8_t *out, uint64_t cap) { (void)out; (void)cap; return 0; }
