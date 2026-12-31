// Subscribe to address configuration keys only. Do not fetch their values.
#import "vein_mac.h"
#import <SystemConfiguration/SystemConfiguration.h>

static SCDynamicStoreRef store;

static void address_changed(SCDynamicStoreRef sender, CFArrayRef keys, void *context) {
    (void)sender;
    if (keys && CFArrayGetCount(keys)) vein_post(0x20000000u | (uint32_t)(uintptr_t)context);
}

int32_t vein_watch_network(uint32_t identifier) {
    @autoreleasepool {
        if (store) {
            SCDynamicStoreSetDispatchQueue(store, NULL);
            CFRelease(store);
            store = NULL;
        }
        if (!identifier) return 1;
        SCDynamicStoreContext context = {0, (void *)(uintptr_t)identifier, NULL, NULL, NULL};
        SCDynamicStoreRef next = SCDynamicStoreCreate(NULL, CFSTR("Vein address review"), address_changed, &context);
        if (!next) return 0;
        NSArray *patterns = @[@"State:/Network/Interface/[^/]+/IPv4", @"State:/Network/Interface/[^/]+/IPv6"];
        if (!SCDynamicStoreSetNotificationKeys(next, NULL, (__bridge CFArrayRef)patterns) ||
            !SCDynamicStoreSetDispatchQueue(next, dispatch_get_global_queue(QOS_CLASS_UTILITY, 0))) {
            CFRelease(next);
            return 0;
        }
        store = next;
        return 1;
    }
}
