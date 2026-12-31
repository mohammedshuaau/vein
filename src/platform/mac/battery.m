// Read only the internal battery. The callback wakes the serial worker for a fresh sample.
#import "vein_mac.h"
#import <IOKit/ps/IOPowerSources.h>
#import <IOKit/ps/IOPSKeys.h>

static CFRunLoopSourceRef source;

int32_t vein_battery_level(void) {
    @autoreleasepool {
        CFTypeRef snapshot = IOPSCopyPowerSourcesInfo();
        if (!snapshot) return -1;
        NSArray *sources = CFBridgingRelease(IOPSCopyPowerSourcesList(snapshot));
        int32_t level = -1;
        for (id item in sources) {
            NSDictionary *info = (__bridge NSDictionary *)IOPSGetPowerSourceDescription(snapshot, (__bridge CFTypeRef)item);
            if (![info[@kIOPSTypeKey] isEqual:@kIOPSInternalBatteryType]) continue;
            NSNumber *current = info[@kIOPSCurrentCapacityKey];
            NSNumber *maximum = info[@kIOPSMaxCapacityKey];
            if (current && maximum.doubleValue > 0 && current.doubleValue >= 0 && current.doubleValue <= maximum.doubleValue) {
                level = (int32_t)(100.0 * current.doubleValue / maximum.doubleValue);
                break;
            }
        }
        CFRelease(snapshot);
        return level;
    }
}

static void power_changed(void *context) {
    vein_post(0x20000000u | (uint32_t)(uintptr_t)context);
}

int32_t vein_watch_battery(uint32_t identifier) {
    if (source) {
        CFRunLoopSourceInvalidate(source);
        CFRelease(source);
        source = NULL;
    }
    if (!identifier) return 1;
    source = IOPSNotificationCreateRunLoopSource(power_changed, (void *)(uintptr_t)identifier);
    if (!source) return 0;
    CFRunLoopAddSource(CFRunLoopGetMain(), source, kCFRunLoopCommonModes);
    CFRunLoopWakeUp(CFRunLoopGetMain());
    return 1;
}
