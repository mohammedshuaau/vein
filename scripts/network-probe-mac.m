// Register the real subscription, then exercise its callback with a local array. No global notification.
#import "../src/platform/mac/network.m"
#include <assert.h>

static uint32_t event;
void vein_post(uint32_t value) { event = value; }

int main(void) {
    @autoreleasepool {
        assert(vein_watch_network(17));
        assert(store);
        assert(vein_watch_network(0));
        assert(!store);
        address_changed(NULL, (__bridge CFArrayRef)@[], (void *)(uintptr_t)17);
        assert(!event);
        address_changed(NULL, (__bridge CFArrayRef)@[@"fixture"], (void *)(uintptr_t)17);
        assert(event == (0x20000000u | 17));
        assert(vein_watch_network(18));
        assert(vein_watch_network(0));
        puts("Network watch passed: registration, callback encoding, cancellation and rearm");
    }
}
