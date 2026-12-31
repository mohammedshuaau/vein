// Recording a new shortcut.
#import "vein_mac.h"

static uint32_t g_recorded;

// Blood's ui handles key presses for its own windows itself, except those meant for a native view
// placed inside one. So an invisible view takes the keyboard while a shortcut is recorded.
@interface VeinRecorder : NSView
@property (nonatomic) BOOL done;
@property (nonatomic) BOOL armed;
@end

@implementation VeinRecorder
- (BOOL)acceptsFirstResponder { return YES; }
- (NSView *)hitTest:(NSPoint)point { (void)point; return nil; }

- (void)finish:(uint32_t)answer {
    if (self.done) return;
    self.done = YES;
    g_recorded = answer;
    vein_post(EV_RECORDED);
}

// A shortcut needs Command, Option or Control, unless it is a function key. Escape cancels.
- (void)keyDown:(NSEvent *)event {
    NSEventModifierFlags f = event.modifierFlags;
    uint32_t mods = (f & NSEventModifierFlagCommand ? 1u : 0u) | (f & NSEventModifierFlagShift ? 2u : 0u) |
                    (f & NSEventModifierFlagOption ? 4u : 0u) | (f & NSEventModifierFlagControl ? 8u : 0u);
    uint32_t key = event.keyCode;
    bool function_key = false;
    const uint32_t f_keys[] = {122, 120, 99, 118, 96, 97, 98, 100, 101, 109, 103, 111};
    for (size_t i = 0; i < 12; i++) function_key = function_key || key == f_keys[i];
    if (key == 53 && mods == 0) [self finish:65535];
    else if (key == 51 && mods == 0) [self finish:65534];  // Delete: no shortcut at all
    else if ((mods & 13u) == 0 && !function_key) NSBeep();
    else [self finish:key | (mods << 16)];
}

// Command chords arrive here first, before the menu bar can act on them.
- (BOOL)performKeyEquivalent:(NSEvent *)event { [self keyDown:event]; return YES; }

// A click elsewhere takes the keyboard away, which cancels — once the starting click has finished.
- (BOOL)resignFirstResponder { if (self.armed) [self finish:65535]; return YES; }
@end

static VeinRecorder *g_recorder;

static NSWindow *record_window(void) {
    for (NSWindow *w in NSApp.windows) {
        if (w.isVisible && [w.title isEqual:@"Vein Settings"]) return w;
    }
    return NSApp.keyWindow ?: panel_window();
}

void vein_record(uint32_t on) {
    VeinRecorder *old = g_recorder;
    g_recorder = nil;
    if (old) {
        NSWindow *window = old.window;
        old.done = YES;
        [old removeFromSuperview];
        // Hand the keyboard back to Blood's own view, the first one in the window that takes it.
        for (NSView *view in window.contentView.subviews) {
            if (view.acceptsFirstResponder) { [window makeFirstResponder:view]; break; }
        }
    }
    if (!on) return;
    NSWindow *target = record_window();
    if (!target) return;
    [NSApp activate];
    [target makeKeyAndOrderFront:nil];
    VeinRecorder *view = [[VeinRecorder alloc] initWithFrame:NSMakeRect(0, 0, 1, 1)];
    [target.contentView addSubview:view positioned:NSWindowAbove relativeTo:nil];
    g_recorder = view;
    [target makeFirstResponder:view];
    // Re-assert focus after the mouse click that started recording finishes, then arm blur-to-cancel.
    dispatch_async(dispatch_get_main_queue(), ^{
        if (g_recorder != view || view.done) return;
        [NSApp activate];
        [target makeKeyAndOrderFront:nil];
        [target makeFirstResponder:view];
        view.armed = YES;
    });
}

uint32_t vein_recorded(void) { return g_recorded; }
