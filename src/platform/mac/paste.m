// Pressing paste in the app that is in front, and the permission for it.
#import "vein_mac.h"

// Whether Vein may move windows and press keys in other apps. `ask == 1` lets the system ask, `ask == 2` also opens its settings, and `ask == 3` is about the app in front.
uint32_t vein_can_paste(uint32_t ask) {
    NSDictionary *how = @{ (__bridge id)kAXTrustedCheckOptionPrompt : ask == 1 || ask == 2 ? @YES : @NO };
    BOOL trusted = AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)how);
    if (!trusted && ask == 2) {
        NSURL *url = [NSURL URLWithString:@"x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility"];
        if (url) [NSWorkspace.sharedWorkspace openURL:url];
    }
    return trusted ? 1 : 0;
}

// Presses Command-V in the frontmost app, then moves the caret left `back` characters for `{cursor}`.
void vein_paste(uint32_t back) {
    if (!AXIsProcessTrusted()) return;
    pid_t expected = NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier;
    int v = vein_key_for('v');
    if (expected <= 0) return;
    uint32_t steps = back > 400 ? 400 : back;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 120 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        if (panel_window().isKeyWindow) return;
        if (NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier != expected) return;
        CGEventSourceRef source = CGEventSourceCreate(kCGEventSourceStateCombinedSessionState);
        for (int down = 1; down >= 0; down--) {
            CGEventRef key = CGEventCreateKeyboardEvent(source, (CGKeyCode)v, down);
            CGEventSetFlags(key, kCGEventFlagMaskCommand);
            CGEventPost(kCGHIDEventTap, key);
            CFRelease(key);
        }
        if (source) CFRelease(source);
        if (steps == 0) return;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 35 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
            if (panel_window().isKeyWindow) return;
            if (NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier != expected) return;
            CGEventSourceRef move_src = CGEventSourceCreate(kCGEventSourceStateCombinedSessionState);
            for (uint32_t i = 0; i < steps; i++) {
                for (int down = 1; down >= 0; down--) {
                    CGEventRef left = CGEventCreateKeyboardEvent(move_src, 123, down);
                    // A key of the shortcut that is still held would make it jump over words.
                    CGEventSetFlags(left, 0);
                    CGEventPost(kCGHIDEventTap, left);
                    CFRelease(left);
                }
            }
            if (move_src) CFRelease(move_src);
        });
    });
}
