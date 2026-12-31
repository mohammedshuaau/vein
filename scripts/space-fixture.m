// A small app with one window, for the workspace walkthrough. It ends by itself after a minute in case nobody quits it.
#import <AppKit/AppKit.h>

int main(void) {
    @autoreleasepool {
        NSApplication *app = NSApplication.sharedApplication;
        NSWindow *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(60, 60, 320, 200) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
        window.title = @"Vein test app";
        [window orderFront:nil];
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 60 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ [app terminate:nil]; });
        [app run];
    }
    return 0;
}
