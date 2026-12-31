// Shortcut recorder and synthetic test keypress hooks on Linux.
#include "vein_linux.h"

static uint32_t g_recorded = 65535;

static uint32_t recording;
void vein_record(uint32_t on) { recording = on; }
uint32_t vein_recorded(void) { return g_recorded; }
void vein_press(uint32_t key, uint32_t mods, uint32_t letter) {
    (void)letter;
    if (!recording) return;
    g_recorded = key == 1 && !mods ? 65535u : key | (mods << 16);
    vein_post(EV_RECORDED);
}
