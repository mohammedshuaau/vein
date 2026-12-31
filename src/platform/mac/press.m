// Key presses for the self-test.
#import "vein_mac.h"

// A key press for Vein's own key window. It is queued inside this process and reaches no other app.
void vein_press(uint32_t key, uint32_t mods, uint32_t letter) {
    @autoreleasepool {
        NSEventModifierFlags f = (mods & 1u ? NSEventModifierFlagCommand : 0) | (mods & 2u ? NSEventModifierFlagShift : 0) |
                                 (mods & 4u ? NSEventModifierFlagOption : 0) | (mods & 8u ? NSEventModifierFlagControl : 0);
        unichar c = (unichar)letter;
        NSString *text = [NSString stringWithCharacters:&c length:1];
        NSInteger window = (NSApp.keyWindow ?: panel_window()).windowNumber;
        for (int up = 0; up < 2; up++) {
            NSEvent *e = [NSEvent keyEventWithType:up ? NSEventTypeKeyUp : NSEventTypeKeyDown location:NSZeroPoint modifierFlags:f
                timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window context:nil characters:text
                charactersIgnoringModifiers:text isARepeat:NO keyCode:(unsigned short)key];
            [NSApp postEvent:e atStart:NO];
        }
    }
}
