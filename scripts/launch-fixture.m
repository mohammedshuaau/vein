// A temporary windowless application that exits on its own, for the launch review walkthrough.
#import <AppKit/AppKit.h>

int main(void) {
    @autoreleasepool {
        NSApplication *app = NSApplication.sharedApplication;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
            [app terminate:nil];
        });
        [app run];
    }
    return 0;
}
