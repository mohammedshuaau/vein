// Focus Mode cannot hide apps here. Wayland forbids it, and under X11 nothing listens yet for the app in front. Vein says so instead of pretending
// (`hides_apps` in src/platform/system.blood). Opening a blocked app from Vein is still refused.
#include "vein_linux.h"

int32_t vein_focus_apps(const uint8_t *names, size_t len) { (void)names; return len == 0; }

uint64_t vein_focus_blocked_name(uint8_t *out, size_t out_len) { (void)out; (void)out_len; return 0; }
