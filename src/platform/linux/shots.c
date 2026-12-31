// Captures on Linux. The user's own programs do the work (src/platform/shots.blood says which), because each desktop has its own way.
#include "vein_linux.h"

uint32_t vein_shot_can(void) { return 0; }
uint32_t vein_shot_access(uint32_t ask) { (void)ask; return 1; }
uint64_t vein_shot_front(uint8_t *out, size_t room) { (void)out; (void)room; return 0; }
uint64_t vein_picture_codes(const uint8_t *s, size_t n, uint8_t *out, size_t room) { (void)s; (void)n; (void)out; (void)room; return 0; }
int32_t vein_pick_colour(void) { return 0; }
uint32_t vein_picked_colour(void) { return 0; }
int32_t vein_film_start(const uint8_t *p, size_t pn, const uint8_t *a, size_t an) { (void)p; (void)pn; (void)a; (void)an; return -2; }
uint32_t vein_film_on(void) { return 0; }
int32_t vein_film_stop(void) { return 0; }
