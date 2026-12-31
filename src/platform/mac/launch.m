// The main queue observes completed launches, never ordinary app switches.
#import "vein_mac.h"

static id observer;

int32_t vein_watch_launch(const uint8_t *target, size_t n, uint32_t identifier) {
    NSNotificationCenter *center = NSWorkspace.sharedWorkspace.notificationCenter;
    if (observer) {
        [center removeObserver:observer];
        observer = nil;
    }
    if (!n) return 1;
    NSString *path = [[NSString alloc] initWithBytes:target length:n encoding:NSUTF8StringEncoding];
    if (!path.isAbsolutePath) return 0;
    NSString *wanted = vein_app_place([NSURL fileURLWithPath:path]);
    observer = [center addObserverForName:NSWorkspaceDidLaunchApplicationNotification
                                   object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note) {
        NSRunningApplication *app = note.userInfo[NSWorkspaceApplicationKey];
        if ([vein_app_place(app.bundleURL) isEqualToString:wanted]) vein_post(0x40000000u | identifier);
    }];
    return observer != nil;
}
