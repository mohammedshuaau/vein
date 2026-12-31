// Use the real power source, without changing it or recording capacity.
#import "../src/platform/mac/battery.m"
#include <assert.h>

static uint32_t event;
void vein_post(uint32_t value) { event = value; }

int main(void) {
    @autoreleasepool {
        int32_t level = vein_battery_level();
        assert(level >= -1 && level <= 100);
        puts(level < 0 ? "Battery unavailable" : "Battery available");
        assert(vein_watch_battery(19) && source);
        power_changed((void *)(uintptr_t)19);
        assert(event == (0x20000000u | 19));
        assert(vein_watch_battery(0) && !source);
        assert(vein_watch_battery(20) && source);
        assert(vein_watch_battery(0) && !source);
        puts("Battery registration, notification, stop and rearm passed");
    }
}
