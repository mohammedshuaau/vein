// A small window of the system that asks for a password. Blood's own fields cannot hide what is typed.
#import "vein_mac.h"
#include <stdatomic.h>
#include <string.h>

#define IMPOSSIBLE UINT64_MAX
// Nobody answered: cancelled, too late, or another question is still open.
#define NO_ANSWER (UINT64_MAX - 1)
// More than any password. A longer one is not taken.
enum { SECRET_MAX = 16384 };
static const double SHOW_PATIENCE = 5, ANSWER_PATIENCE = 300;

static atomic_bool g_asking;

// Shared by the thread that waits and the main one. Whoever lets go last wipes what is left.
@interface VeinSecret : NSObject {
@public
    uint8_t bytes[SECRET_MAX];
}
@property (atomic) size_t length;
@property (atomic) BOOL over, given;
@property (nonatomic, strong) dispatch_semaphore_t shown, answered;
@property (nonatomic, strong) NSPanel *panel;
@property (nonatomic, strong) NSSecureTextField *field;
- (void)cancel:(id)sender;
@end

@interface VeinSecretPanel : NSPanel
@property (nonatomic, weak) VeinSecret *owner;
@end

@implementation VeinSecretPanel
- (BOOL)canBecomeKeyWindow { return YES; }
// A field keeps Escape for itself, and the button that has it never hears of it.
- (void)sendEvent:(NSEvent *)event {
    if (event.type == NSEventTypeKeyDown && event.keyCode == 53) [self.owner cancel:nil];
    else [super sendEvent:event];
}
// Vein's menu, which would know these keys, belongs to Blood.
- (BOOL)performKeyEquivalent:(NSEvent *)event {
    NSEventModifierFlags held = event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagShift | NSEventModifierFlagOption | NSEventModifierFlagControl);
    NSString *key = event.charactersIgnoringModifiers;
    if (held == NSEventModifierFlagCommand && [key isEqual:@"v"]) return [self.firstResponder tryToPerform:@selector(paste:) with:self];
    if (held == NSEventModifierFlagCommand && [key isEqual:@"a"]) return [self.firstResponder tryToPerform:@selector(selectAll:) with:self];
    return [super performKeyEquivalent:event];
}
@end

@implementation VeinSecret
- (void)dealloc { memset_s(bytes, sizeof bytes, 0, sizeof bytes); }

- (void)close {
    if (!self.panel) return;
    // AppKit's own copies are out of reach. What can be emptied is emptied.
    [self.field abortEditing];
    self.field.stringValue = @"";
    NSPanel *panel = self.panel;
    [panel orderOut:nil];
    // It is still busy with the key or click that ended it.
    dispatch_async(dispatch_get_main_queue(), ^{ panel.contentView = nil; });
    self.panel = nil;
    self.field = nil;
}

- (void)accept:(id)sender {
    (void)sender;
    if (self.over || !self.panel) return;
    CFStringRef typed = (__bridge CFStringRef)self.field.stringValue;
    CFIndex used = 0, letters = CFStringGetLength(typed);
    CFIndex taken = CFStringGetBytes(typed, CFRangeMake(0, letters), kCFStringEncodingUTF8, 0, false, bytes, sizeof bytes, &used);
    // A part of a password is none.
    if (taken != letters) { NSBeep(); memset_s(bytes, sizeof bytes, 0, sizeof bytes); return; }
    self.length = (size_t)used;
    self.given = YES;
    [self end];
}

- (void)cancel:(id)sender { (void)sender; if (!self.over && self.panel) [self end]; }

- (void)end {
    self.over = YES;
    [self close];
    dispatch_semaphore_signal(self.answered);
}

- (void)show:(NSString *)title words:(NSString *)words {
    NSTextField *head = [NSTextField wrappingLabelWithString:title], *body = [NSTextField wrappingLabelWithString:words];
    head.font = [NSFont boldSystemFontOfSize:NSFont.systemFontSize];
    head.selectable = body.selectable = NO;
    body.hidden = words.length == 0;
    self.field = [NSSecureTextField new];
    self.field.accessibilityLabel = title;
    self.field.target = self;
    self.field.action = @selector(accept:);
    self.field.cell.sendsActionOnEndEditing = NO;
    NSButton *no = [NSButton buttonWithTitle:@"Cancel" target:self action:@selector(cancel:)], *yes = [NSButton buttonWithTitle:@"OK" target:self action:@selector(accept:)];
    no.keyEquivalent = @"\033";
    yes.keyEquivalent = @"\r";
    NSStackView *buttons = [NSStackView stackViewWithViews:@[ [NSView new], no, yes ]], *all = [NSStackView stackViewWithViews:@[ head, body, self.field, buttons ]];
    all.orientation = NSUserInterfaceLayoutOrientationVertical;
    all.alignment = NSLayoutAttributeLeading;
    all.spacing = 12;
    all.edgeInsets = NSEdgeInsetsMake(8, 20, 20, 20);
    static const CGFloat WIDE = 320;
    head.preferredMaxLayoutWidth = body.preferredMaxLayoutWidth = WIDE;
    // Beside the app that is in use and without changing to Vein, so that the user is back there afterwards.
    VeinSecretPanel *made = [[VeinSecretPanel alloc] initWithContentRect:NSMakeRect(0, 0, WIDE + 40, 160)
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskFullSizeContentView | NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:NO];
    made.owner = self;
    self.panel = made;
    self.panel.title = title;
    self.panel.titleVisibility = NSWindowTitleHidden;
    self.panel.titlebarAppearsTransparent = YES;
    self.panel.releasedWhenClosed = NO;
    self.panel.hidesOnDeactivate = NO;
    // Blood hides the whole app when the launcher closes.
    self.panel.canHide = NO;
    self.panel.sharingType = NSWindowSharingNone;
    self.panel.collectionBehavior = NSWindowCollectionBehaviorMoveToActiveSpace | NSWindowCollectionBehaviorFullScreenAuxiliary;
    self.panel.level = MAX(NSModalPanelWindowLevel, panel_window().level + 1);
    self.panel.contentView = all;
    [NSLayoutConstraint activateConstraints:@[ [self.field.widthAnchor constraintEqualToConstant:WIDE], [self.field.trailingAnchor constraintEqualToAnchor:all.trailingAnchor constant:-20],
        [buttons.trailingAnchor constraintEqualToAnchor:self.field.trailingAnchor],
        [head.widthAnchor constraintLessThanOrEqualToConstant:WIDE], [body.widthAnchor constraintLessThanOrEqualToConstant:WIDE] ]];
    [self.panel setContentSize:all.fittingSize];
    [self.panel center];
    self.panel.initialFirstResponder = self.field;
    [self.panel makeKeyAndOrderFront:nil];
    [self.panel makeFirstResponder:self.field];
}
@end

static NSString *short_text(const uint8_t *s, size_t n, NSUInteger most) {
    NSString *text = s && n && n < 65536 ? [[NSString alloc] initWithBytes:s length:n encoding:NSUTF8StringEncoding] : nil;
    if (text.length > most) text = [text substringWithRange:[text rangeOfComposedCharacterSequencesForRange:NSMakeRange(0, most)]];
    return text ?: @"";
}

// Waits in short steps, because the main thread may be waiting for this one when Vein quits.
static BOOL came(dispatch_semaphore_t it, double patience) {
    for (double waited = 0; waited < patience; waited += 0.1) {
        if (dispatch_semaphore_wait(it, dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC)) == 0) return YES;
        if (vein_media_stop(2)) return NO;
    }
    return NO;
}

uint64_t vein_ask_secret(const uint8_t *title, size_t tn, const uint8_t *words, size_t wn, uint8_t *out, uint64_t room) {
    if (NSThread.isMainThread || !NSApp) return IMPOSSIBLE;
    if (atomic_exchange(&g_asking, true)) return NO_ANSWER;
    uint64_t length = NO_ANSWER;
    @autoreleasepool {
        VeinSecret *ask = [VeinSecret new];
        ask.shown = dispatch_semaphore_create(0);
        ask.answered = dispatch_semaphore_create(0);
        NSString *head = short_text(title, tn, 200), *body = short_text(words, wn, 1000);
        dispatch_async(dispatch_get_main_queue(), ^{
            if (!ask.over) [ask show:head.length ? head : @"Password" words:body];
            dispatch_semaphore_signal(ask.shown);
        });
        BOOL shown = came(ask.shown, SHOW_PATIENCE), done = shown && came(ask.answered, ANSWER_PATIENCE);
        if (done && ask.given) {
            length = ask.length;
            if (out && length <= room) memcpy(out, ask->bytes, length);
            memset_s(ask->bytes, sizeof ask->bytes, 0, sizeof ask->bytes);
        } else {
            dispatch_async(dispatch_get_main_queue(), ^{ ask.over = YES; [ask close]; });
            if (!shown && !vein_media_stop(2)) length = IMPOSSIBLE;
        }
    }
    atomic_store(&g_asking, false);
    return length;
}
