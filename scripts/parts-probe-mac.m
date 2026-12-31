// Checks the parts of the Mac that need a permission, with stand-ins for what would ask for one: src/platform/mac/drag.m, secret.m, expand.m, dictate.m and tabs.m.
// PART says which one is built in. No key of the user is heard, no browser is asked, no sound is recorded, and the keyboard stays where it is.
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>
#include <stdatomic.h>
#include <stdio.h>

static int g_bad;
static _Atomic uint32_t g_quitting, g_posted[32];
void vein_post(uint32_t event) { atomic_fetch_add(&g_posted[event & 31], 1); }
uint32_t vein_media_stop(uint32_t how) { (void)how; return atomic_load(&g_quitting); }
static NSWindow *g_panel;
NSWindow *panel_window(void) { return g_panel; }
void vein_on_main(dispatch_block_t work) { if (NSThread.isMainThread) work(); else dispatch_sync(dispatch_get_main_queue(), work); }
static void check(const char *what, BOOL ok) { printf("%s  %s\n", ok ? "ok" : "NOT", what); if (!ok) g_bad++; }

// Asks for events the way Blood's loop does.
__attribute__((unused)) static void pump(double seconds, BOOL (^until)(void)) {
    double end = NSProcessInfo.processInfo.systemUptime + seconds;
    while (NSProcessInfo.processInfo.systemUptime < end && !(until && until())) @autoreleasepool {
        NSEvent *e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:0.02] inMode:NSDefaultRunLoopMode dequeue:YES];
        if (e) [NSApp sendEvent:e];
    }
}

#if PART == 1
static NSUInteger g_buttons;
// A drop on a window of somebody else must not do anything there, so the checks allow no operation.
#define NSDragOperationCopy NSDragOperationNone
#define pressedMouseButtons probeButtons
@interface NSEvent (Probe)
+ (NSUInteger)probeButtons;
@end
@implementation NSEvent (Probe)
+ (NSUInteger)probeButtons { return g_buttons; }
@end
#import "../src/platform/mac/drag.m"

static void checks(void) {
    const uint8_t *text = (const uint8_t *)"made up";
    NSInteger general = NSPasteboard.generalPasteboard.changeCount;
    NSWindow *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(20, 20, 60, 40) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
    window.releasedWhenClosed = NO;
    check("without a held button nothing begins", vein_drag_out(2, text, 7) == 0);
    g_buttons = 1;
    check("nor without a window", vein_drag_out(2, text, 7) == 0);
    [window orderBack:nil];
    g_panel = window;
    check("nothing to drag", vein_drag_out(2, NULL, 7) == 0 && vein_drag_out(2, text, 0) == 0 && vein_drag_out(3, text, 7) == 0 && vein_drag_out(2, (const uint8_t *)"\xff\xfe", 2) == 0);
    check("files that are not there", vein_drag_out(1, (const uint8_t *)"/not/there\nrelative", 19) == 0);
    check("files are taken by their paths", files_in(@"/etc/hosts\n\n/not/there\n/usr").count == 2);
    check("a long text gets a small picture", picture_of([@"" stringByPaddingToLength:9000 withString:@"word\n" startingAtIndex:0]).size.width <= 296);
    check("a drag begins", vein_drag_out(2, text, 7) == 1);
    check("only one at a time", vein_drag_out(2, text, 7) == 0);
    __block BOOL up = NO;
    id watch = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskLeftMouseUp handler:^NSEvent *(NSEvent *e) { up = up || e.locationInWindow.x == -10000; return e; }];
    // The button is only said to be held, so its release is made up as well, for this program alone. No window of anybody else hears of it.
    __block int by = 0;
    dispatch_source_t release = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_global_queue(0, 0));
    dispatch_source_set_timer(release, dispatch_time(DISPATCH_TIME_NOW, 200 * NSEC_PER_MSEC), 200 * NSEC_PER_MSEC, 0);
    dispatch_source_set_event_handler(release, ^{
        if (++by > 10) _exit(3);
        CGPoint at = CGPointZero;
        CGEventRef one = CGEventCreate(NULL);
        if (one) { at = CGEventGetLocation(one); CFRelease(one); }
        CGEventRef e = CGEventCreateMouseEvent(NULL, kCGEventLeftMouseUp, at, kCGMouseButtonLeft);
        if (e) { CGEventPostToPid(getpid(), e); CFRelease(e); }
    });
    dispatch_resume(release);
    pump(2, ^BOOL { return g_drag == nil && up; });
    dispatch_source_cancel(release);
    check("it runs and ends inside Blood's way of asking for events", g_drag == nil);
    check("and Blood hears that the button is up, far from everything", up);
    [NSEvent removeMonitor:watch];
    check("the clipboard was not touched", NSPasteboard.generalPasteboard.changeCount == general);
    [window orderOut:nil];
}

#elif PART == 2
// Behind everything and without the keyboard, unless it is asked for by hand.
static BOOL g_front;
@interface NSWindow (Probe)
- (void)probeShow:(id)sender;
@end
@implementation NSWindow (Probe)
- (void)probeShow:(id)sender { if (g_front) [self makeKeyAndOrderFront:sender]; else [self orderBack:sender]; }
@end
#define makeKeyAndOrderFront probeShow
#import "../src/platform/mac/secret.m"
#undef makeKeyAndOrderFront

static NSWindow *asking(void) {
    for (NSWindow *w in NSApp.windows) if ([w isKindOfClass:VeinSecretPanel.class] && w.visible) return w;
    return nil;
}

// The system brings keys only to the window that has the keyboard. Another one gets them straight.
static void press(NSWindow *window, NSString *letters, unsigned short code) {
    NSEvent *e = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime
        windowNumber:window.windowNumber context:nil characters:letters charactersIgnoringModifiers:letters isARepeat:NO keyCode:code];
    if (g_front) [NSApp postEvent:e atStart:NO];
    else if (![window performKeyEquivalent:e]) [window sendEvent:e];
}

// Letters reach a field only in the window that has the keyboard, so they are put where the system would put them.
static void type(NSWindow *window, NSString *letters) {
    NSText *editor = [window fieldEditor:NO forObject:window.initialFirstResponder];
    if (editor) [(NSTextView *)editor insertText:letters replacementRange:NSMakeRange(NSNotFound, 0)];
}

// Asks on another thread, does something to the window, and gives the answer.
static uint64_t ask(uint8_t *out, uint64_t room, void (^act)(NSWindow *)) {
    __block uint64_t said = 0;
    __block atomic_bool done = false;
    const char *title = "Password for é", *words = "It is only used once, and it is not kept anywhere on this computer. Nobody else sees it.";
    dispatch_async(dispatch_get_global_queue(0, 0), ^{ said = vein_ask_secret((const uint8_t *)title, strlen(title), (const uint8_t *)words, strlen(words), out, room); atomic_store(&done, true); });
    pump(3, ^BOOL { return asking() != nil; });
    act(asking());
    pump(3, ^BOOL { return atomic_load(&done); });
    if (!atomic_load(&done)) return 99;
    pump(0.05, nil);
    return said;
}

static void picture(NSWindow *w, const char *file) {
    NSView *v = w.contentView;
    [v layoutSubtreeIfNeeded];
    NSBitmapImageRep *rep = [v bitmapImageRepForCachingDisplayInRect:v.bounds];
    [v cacheDisplayInRect:v.bounds toBitmapImageRep:rep];
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
    [NSColor.grayColor setFill];
    NSRectFillUsingOperation(v.bounds, NSCompositingOperationDestinationOver);
    [NSGraphicsContext restoreGraphicsState];
    [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:@(file) atomically:YES];
}

static void checks(void) {
    __block uint8_t out[64];
    memset(out, 0, sizeof out);
    uint8_t *to = out;
    check("not on the main thread, which would wait for itself", vein_ask_secret(NULL, 0, NULL, 0, to, 64) == UINT64_MAX);
    uint64_t n = 0;
    if (getenv("VEIN_SECRET_FRONT")) {
        g_front = YES;
        __block BOOL key = NO, safe = NO;
        uint64_t got = ask(to, 64, ^(NSWindow *w) { pump(0.3, nil); key = w.isKeyWindow; safe = IsSecureEventInputEnabled(); press(w, @"a", 0); press(w, @"\r", 36); });
        check("a key and Return arrive the way Blood passes events on", got == 1 && out[0] == 'a');
        n = ask(to, 64, ^(NSWindow *w) { pump(0.3, nil); press(w, @"\033", 53); });
        if (n) printf("    (it said %llu)\n", n);
        check("Escape as well", n == NO_ANSWER);
        check("in front it takes the keyboard, and the system guards it", key && safe);
        check("and gives it back", !IsSecureEventInputEnabled());
        return;
    }
    __block BOOL hidden = NO, fits = NO;
    n = ask(to, 64, ^(NSWindow *w) {
        hidden = [w.initialFirstResponder isKindOfClass:NSSecureTextField.class] && w.sharingType == NSWindowSharingNone && !w.canHide;
        fits = w.frame.size.height > 120 && w.frame.size.height < 400 && w.frame.size.width == 360;
        if (!fits) printf("    (%g x %g)\n", w.frame.size.width, w.frame.size.height);
        const char *file = getenv("VEIN_SECRET_PICTURE");
        if (file) picture(w, file);
        type(w, @"aé1"); press(w, @"\r", 36);
    });
    check("the field hides what is typed, and pictures of the screen leave it out", hidden);
    check("the window has a sensible size", fits);
    check("what was typed comes with Return", n == 4 && memcmp(out, "aé1", 4) == 0);
    check("and the window is gone", asking() == nil);
    memset(out, 0, sizeof out);
    check("Escape is no answer", ask(to, 64, ^(NSWindow *w) { type(w, @"x"); press(w, @"\033", 53); }) == NO_ANSWER && out[0] == 0);
    check("and not the same as an empty password", ask(to, 64, ^(NSWindow *w) { press(w, @"\r", 36); }) == 0);
    check("without room only the length comes", ask(to, 2, ^(NSWindow *w) { type(w, @"abc"); press(w, @"\r", 36); }) == 3 && out[0] == 0);
    __block uint64_t second = 9;
    check("a second question does not cover the first", ask(to, 64, ^(NSWindow *w) {
        dispatch_group_t both = dispatch_group_create();
        dispatch_group_async(both, dispatch_get_global_queue(0, 0), ^{ second = vein_ask_secret(NULL, 0, NULL, 0, to, 64); });
        dispatch_group_wait(both, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC));
        press(w, @"\033", 53);
    }) == NO_ANSWER && second == NO_ANSWER);
    double from = NSProcessInfo.processInfo.systemUptime;
    n = ask(to, 64, ^(NSWindow *w) { (void)w; atomic_store(&g_quitting, 1); });
    check("when Vein quits it ends at once", n == NO_ANSWER && NSProcessInfo.processInfo.systemUptime - from < 1.5 && asking() == nil);
}
#elif PART == 3
static bool g_may, g_trusted, g_secure, g_on;
static int g_asked, g_field;
static NSMutableArray *g_keys;
static NSRunningApplication *g_app;
static bool probe_may(void) { return g_may; }
static bool probe_ask(void) { g_asked++; return false; }
static Boolean probe_trusted(void) { return g_trusted; }
static Boolean probe_secure(void) { return g_secure; }
static bool probe_is_on(CFMachPortRef tap) { (void)tap; return g_on; }
static void probe_enable(CFMachPortRef tap, bool on) { (void)tap; g_on = on; }
static void probe_port(CFMachPortRef port, void *message, CFIndex size, void *info) { (void)port; (void)message; (void)size; (void)info; }
static CFMachPortRef probe_tap(CGEventTapLocation at, CGEventTapPlacement place, CGEventTapOptions how, CGEventMask what, CGEventTapCallBack call, void *info) {
    (void)at; (void)place; (void)what; (void)call; (void)info;
    g_on = true;
    return how == kCGEventTapOptionListenOnly ? CFMachPortCreate(NULL, probe_port, NULL, NULL) : NULL;
}
static void probe_post(CGEventTapLocation at, CGEventRef event) { (void)at; [g_keys addObject:(__bridge id)event]; }
// 0 an ordinary field, 1 one for passwords, 2 an app that knows nothing of this.
static AXError probe_attribute(AXUIElementRef from, CFStringRef name, CFTypeRef *out) {
    if (g_field == 2) return kAXErrorCannotComplete;
    *out = CFEqual(name, kAXSubroleAttribute) ? CFRetain(g_field ? CFSTR("AXSecureTextField") : CFSTR("AXStandardWindow")) : CFRetain(from);
    return kAXErrorSuccess;
}
@interface NSWorkspace (Probe)
@property (readonly) NSRunningApplication *probeFront;
@end
@implementation NSWorkspace (Probe)
- (NSRunningApplication *)probeFront { return g_app; }
@end
#define frontmostApplication probeFront
#define CGPreflightListenEventAccess probe_may
#define CGRequestListenEventAccess probe_ask
#define AXIsProcessTrusted probe_trusted
#define IsSecureEventInputEnabled probe_secure
#define CGEventTapCreate probe_tap
#define CGEventTapEnable probe_enable
#define CGEventTapIsEnabled probe_is_on
#define CGEventPost probe_post
#define AXUIElementCopyAttributeValue probe_attribute
#import "../src/platform/mac/expand.m"

static void key(CGKeyCode code, NSString *letters, CGEventFlags flags, int64_t mark) {
    CGEventRef e = CGEventCreateKeyboardEvent(NULL, code, true);
    CGEventSetFlags(e, flags);
    UniChar text[64];
    NSUInteger n = MIN(letters.length, 64u);
    [letters getCharacters:text range:NSMakeRange(0, n)];
    if (letters) CGEventKeyboardSetUnicodeString(e, n, text);
    CGEventSetIntegerValueField(e, kCGEventSourceUserData, mark);
    heard(NULL, kCGEventKeyDown, e, NULL);
    CFRelease(e);
}
static void type(NSString *text) { for (NSUInteger i = 0; i < text.length; i++) key(0, [text substringWithRange:NSMakeRange(i, 1)], 0, 0); }
static NSString *found(void) { uint8_t out[200]; uint64_t n = vein_expand_found(out, sizeof out); return [[NSString alloc] initWithBytes:out length:n encoding:NSUTF8StringEncoding]; }
static int32_t watch(const char *words, uint32_t ask) { return vein_expand_watch((const uint8_t *)words, strlen(words), ask); }
static void click(void) { CGEventRef e = CGEventCreateMouseEvent(NULL, kCGEventLeftMouseDown, CGPointZero, 0); heard(NULL, kCGEventLeftMouseDown, e, NULL); CFRelease(e); }

static void use_layout(NSString *name) {
    NSArray *some = CFBridgingRelease(TISCreateInputSourceList((__bridge CFDictionaryRef)@{ (__bridge id)kTISPropertyInputSourceID : name }, true));
    CFDataRef data = some.count ? TISGetInputSourceProperty((__bridge TISInputSourceRef)some[0], kTISPropertyUnicodeKeyLayoutData) : NULL;
    os_unfair_lock_lock(&g_lock);
    if (g_layout) CFRelease(g_layout);
    g_layout = data ? CFRetain(data) : NULL;
    g_composes = false;
    os_unfair_lock_unlock(&g_lock);
}

static void checks(void) {
    g_keys = [NSMutableArray array];
    g_app = [NSRunningApplication runningApplicationsWithBundleIdentifier:@"com.apple.finder"].firstObject;
    check("without the permission it does not watch, and does not ask", watch("addr", 0) == -1 && g_asked == 0 && !g_tap && !g_text);
    check("it asks only when it may", watch("addr", 1) == -1 && g_asked == 1);
    g_may = true;
    check("with it, it watches", watch("addr\n;sig\nêtre\n😀b", 0) == 1 && g_tap && g_loop);
    use_layout(@"com.apple.keylayout.US");
    type(@"my addr");
    check("a keyword is told once", atomic_load(&g_posted[EV_EXPAND]) == 1 && vein_expand_found(NULL, 0) == 4 && [found() isEqual:@"addr"] && found().length == 0);
    type(@"myaddr"); check("not inside a word", found().length == 0);
    click(); type(@"ad"); click(); type(@"dr"); check("a click forgets", found().length == 0);
    click(); type(@"ad"); key(123, @"\uF702", kCGEventFlagMaskSecondaryFn, 0); type(@"dr"); check("an arrow forgets", found().length == 0);
    click(); type(@"ad"); key(1, @"s", kCGEventFlagMaskCommand, 0); type(@"dr"); check("a shortcut forgets", found().length == 0);
    click(); type(@"ad"); quiet_now(NULL, NULL); type(@"dr"); check("ten quiet seconds forget", found().length == 0);
    click(); type(@"adx"); key(kVK_Delete, @"\x7f", 0, 0); type(@"dr"); check("a corrected mistake counts", [found() isEqual:@"addr"]);
    click(); type(@"add"); key(0, @"x", 0, OWN_KEYS); type(@"r"); check("Vein's own keys are not heard", [found() isEqual:@"addr"]);
    click(); type(@";s"); heard(NULL, kCGEventTapDisabledByTimeout, NULL, NULL); type(@"ig"); check("a pause of the system forgets and is ended", found().length == 0 && g_on);
    click(); key(0, @"😀", 0, 0); type(@"b"); check("a letter outside the first plane", [found() isEqual:@"😀b"]);
    use_layout(@"com.apple.keylayout.French");
    click(); key(33, nil, 0, 0); key(14, nil, 0, 0);
    // The rest by their letters, which the event brings along.
    type(@"tre"); check("an accent and its letter, as in French", [found() isEqual:@"être"]);
    g_composes = true; click(); type(@"addr"); check("nothing while an input method composes", found().length == 0);
    use_layout(@"com.apple.keylayout.US");
    g_secure = true; click(); type(@"addr"); check("nothing in a field for passwords", found().length == 0 && g_ring.count == 0);
    g_secure = false; g_trusted = true; g_field = 1; click(); type(@"addr"); check("nor in one that only Accessibility knows", found().length == 0 && g_ring.count == 0);
    g_field = 2; click(); type(@"addr"); check("an app that knows nothing of fields still works", [found() isEqual:@"addr"]);
    g_field = 0; click(); type(@"addr"); g_field = 1; check("a field for passwords that is there by now gets nothing", found().length == 0);
    g_field = 0; click(); type(@"addr"); NSRunningApplication *was = g_app; g_app = [NSRunningApplication currentApplication]; check("nor does another app", found().length == 0);
    g_app = was; click(); type(@"addr"); g_found_at -= 3; check("nor after two seconds", found().length == 0);
    atomic_store(&g_own_key, true); click(); type(@"addr"); check("nothing in Vein's own windows", found().length == 0 && g_ring.count == 0);
    atomic_store(&g_own_key, false);
    check("nothing is taken back without a keyword", vein_erase(4) == 0 && g_keys.count == 0);
    click(); type(@"addr"); found();
    check("too much is not taken back", vein_erase(49) == 0 && g_keys.count == 0);
    g_trusted = false; check("nor without the permission", vein_erase(4) == -1 && g_keys.count == 0); g_trusted = true;
    BOOL good = vein_erase(4) == 1 && g_keys.count == 8;
    for (id e in g_keys) good = good && CGEventGetIntegerValueField((__bridge CGEventRef)e, kCGEventSourceUserData) == OWN_KEYS && CGEventGetIntegerValueField((__bridge CGEventRef)e, kCGKeyboardEventKeycode) == kVK_Delete;
    check("a keyword is taken back with marked keys", good);
    check("and only once", vein_erase(4) == 0);
    click(); type(@"addr"); found(); type(@"x"); check("not when somebody typed on", vein_erase(4) == 0);
    click(); type(@"addr"); found(); g_app = [NSRunningApplication currentApplication]; check("not in another app", vein_erase(4) == 0); g_app = was;
    __block int32_t last = 0; __block atomic_bool done = false;
    dispatch_async(dispatch_get_global_queue(0, 0), ^{
        for (int i = 0; i < 40; i++) { watch(i % 2 ? "" : "addr", 0); }
        last = watch("ab", 0); g_on = false; last += watch("ab", 0);
        atomic_store(&done, true);
    });
    pump(5, ^BOOL { return atomic_load(&done); });
    check("switching on and off many times, from another thread", atomic_load(&done) && last == 2);
    check("too long a list is refused", vein_expand_watch((const uint8_t *)"x", KEYS_TEXT + 1u, 0) == 0 && vein_expand_watch(NULL, 5, 0) == 0);
    check("ending lets go of everything", watch("", 0) == 1 && !g_tap && !g_loop && !g_text && g_ring.count == 0);
}

#elif PART == 4
#import "../src/platform/mac/dictate.m"

static void checks(void) {
    uint8_t out[64];
    check("there is nothing before it began", vein_spoken_words(out, sizeof out) == 0);
    check("a program that does not say why cannot listen, and does not crash", vein_dictate(1, NULL, 0) == -2 && vein_dictate(1, (const uint8_t *)"en-US", 5) == -2);
    check("odd questions are refused", vein_dictate(3, NULL, 0) == 0 && vein_dictate(1, NULL, 5) == 0 && vein_dictate(1, out, 36) == 0);
    check("ending what is not on", vein_dictate(0, NULL, 0) == 1 && vein_dictate(2, NULL, 0) == 1 && vein_spoken_words(out, sizeof out) == 0);
    check("the system's parts are there", loaded());
    check("a language that nobody speaks", recogniser_for(@"xx-XX") == nil);
    printf("    (on this Mac: %s)\n", recogniser_for(@"").locale.localeIdentifier.UTF8String ?: "no language is on it");
    NSArray *all = @[@"en-GB", @"en-US", @"de-DE", @"de-AT"];
    check("the user's language, also of a country without its own", [languages(@"", @[@"en_MV", @"de-DE"], all) isEqual:@[@"en-MV", @"en-US", @"en-GB", @"de-DE", @"de-AT"]]);
    check("a chosen one and no other", [languages(@"de-DE", @[@"en_US"], all) isEqual:@[@"de-DE"]]);
    VeinDictation *d = [VeinDictation new];
    take_words(d, @"Hello", NO); take_words(d, @"Hello there friend.", YES); take_words(d, @"How", NO); take_words(d, @"How are you", YES);
    check("words after a pause come behind the others", [joined(d.kept, d.last) isEqual:@"Hello there friend. How are you"]);
    d = [VeinDictation new];
    take_words(d, @"Hello there friend.", YES); take_words(d, @"Hello there friend, how are you", YES); take_words(d, @"", YES);
    check("but not twice when the system repeats them", [joined(d.kept, d.last) isEqual:@"Hello there friend, how are you"]);
    d = [VeinDictation new];
    take_words(d, @"I scream", NO); take_words(d, @"Ice cream", NO);
    check("the system may think again", [joined(d.kept, d.last) isEqual:@"Ice cream"]);
    uint32_t before = atomic_load(&g_posted[EV_SPOKEN]);
    __block NSString *said = nil;
    dispatch_sync(work_queue(), ^{ g_now = [VeinDictation new]; take_words(g_now, @"é ü", NO); end_soon(g_now); said = g_state; });
    uint64_t n = vein_spoken_words(out, sizeof out);
    check("the end is told with the words", [said isEqual:@"done"] && n == 10 && memcmp(out, "done\né ü", 10) == 0 && atomic_load(&g_posted[EV_SPOKEN]) == before + 1);
    memset(out, 0, sizeof out); check("without room only the length comes", vein_spoken_words(out, 5) == 10 && out[0] == 0);
    dispatch_sync(work_queue(), ^{ g_now = [VeinDictation new]; finish(g_now, NO); });
    check("a failure without words is told", vein_spoken_words(out, sizeof out) == 4 && memcmp(out, "bad\n", 4) == 0);
    tell(@"on", [@"" stringByPaddingToLength:70000 withString:@"a" startingAtIndex:0]); check("the words have a limit", vein_spoken_words(NULL, 0) == 60003);
    vein_dictate(2, NULL, 0); check("thrown away is gone at once", vein_spoken_words(out, sizeof out) == 0);
}

#elif PART == 5
// A browser made of data. Each window: its number, its mode, its tabs.
static NSArray *g_windows;
static OSStatus g_send = noErr, g_permit = noErr;
static int g_sent, g_slow;
static OSStatus probe_send(const AppleEvent *event, AppleEvent *reply, AESendMode mode, long wait);
static OSStatus probe_permit(const AEAddressDesc *target, AEEventClass kind, AEEventID one, Boolean ask) { (void)target; (void)kind; (void)one; (void)ask; if (g_slow) sleep((unsigned)g_slow); return g_permit; }
#define AESendMessage probe_send
#define AEDeterminePermissionToAutomateTarget probe_permit
#import "../src/platform/mac/tabs.m"

static NSAppleEventDescriptor *list(NSArray<NSString *> *texts) {
    NSAppleEventDescriptor *l = [NSAppleEventDescriptor listDescriptor];
    for (NSString *t in texts) [l insertDescriptor:[NSAppleEventDescriptor descriptorWithString:t] atIndex:0];
    return l;
}
static NSAppleEventDescriptor *field(NSAppleEventDescriptor *spec, OSType key) { return [[spec coerceToDescriptorType:typeAERecord] descriptorForKeyword:key]; }

// Understands exactly the three questions, the way a browser would read them.
static OSStatus probe_send(const AppleEvent *event, AppleEvent *reply, AESendMode mode, long wait) {
    g_sent++;
    if (g_send != noErr) return g_send;
    if (!(mode & kAEDoNotPromptForUserConsent) || !(mode & kAENeverInteract) || wait > 120) return paramErr;
    AEDesc copy; AEDuplicateDesc(event, &copy);
    NSAppleEventDescriptor *e = [[NSAppleEventDescriptor alloc] initWithAEDescNoCopy:&copy], *spec = [e paramDescriptorForKeyword:keyDirectObject], *answer = nil;
    if (e.eventClass != 'core' || e.eventID != 'getd' || field(spec, 'want').typeCodeValue != 'prop' || field(spec, 'form').enumCodeValue != 'prop') return errAEEventNotHandled;
    OSType what = field(spec, 'seld').typeCodeValue;
    NSAppleEventDescriptor *from = field(spec, 'from');
    if (what == 'ID  ' && field(from, 'want').typeCodeValue == 'cwin' && field(from, 'form').enumCodeValue == 'indx') answer = list([g_windows valueForKey:@"id"]);
    BOOL tabs = what == 'URL ' && field(from, 'want').typeCodeValue == 'CrTb';
    NSAppleEventDescriptor *window = tabs ? field(from, 'from') : from;
    for (NSDictionary *w in g_windows) if (!answer && field(window, 'form').enumCodeValue == 'ID  ' && [field(window, 'seld').stringValue isEqual:w[@"id"]]) {
        if (tabs) answer = list(w[@"tabs"]);
        else if (what == 'mode' && w[@"mode"]) answer = [NSAppleEventDescriptor descriptorWithString:w[@"mode"]];
    }
    NSAppleEventDescriptor *r = [NSAppleEventDescriptor appleEventWithEventClass:kCoreEventClass eventID:kAEAnswer targetDescriptor:nil returnID:0 transactionID:0];
    if (answer) [r setParamDescriptor:answer forKeyword:keyDirectObject]; else [r setParamDescriptor:[NSAppleEventDescriptor descriptorWithInt32:-1728] forKeyword:keyErrorNumber];
    return AEDuplicateDesc(r.aeDesc, reply);
}
static NSString *tabs(void) { return read_tabs(getpid(), NSProcessInfo.processInfo.systemUptime + 5); }

static void checks(void) {
    NSDictionary *one = @{ @"id" : @"11", @"mode" : @"normal", @"tabs" : @[@"https://a.example/é?x=1", @"chrome://settings", @"file:///etc/hosts", @"HTTP://b.example/", @"https://c.example/\nhttps://not.one"] };
    NSDictionary *secret = @{ @"id" : @"12", @"mode" : @"incognito", @"tabs" : @[@"https://secret.example/"] }, *odd = @{ @"id" : @"13", @"tabs" : @[@"https://unknown.example/"] };
    NSDictionary *two = @{ @"id" : @"14", @"mode" : @"normal", @"tabs" : @[@"https://d.example/"] };
    g_windows = @[one, secret, two];
    check("nothing is missing when every window answers", [tabs() hasPrefix:@"ok\n"]);
    g_sent = 0;
    g_windows = @[one, secret, odd, two];
    check("tabs of ordinary windows, only pages of the web, and that some are missing", [tabs() isEqual:@"part\nhttps://a.example/é?x=1\nHTTP://b.example/\nhttps://d.example/"]);
    check("private windows are not even asked", g_sent == 7);
    g_windows = @[odd]; check("a browser that does not say what is private tells nothing", [tabs() isEqual:@"none"]);
    g_windows = @[secret]; check("only private windows", [tabs() isEqual:@"ok"]);
    g_windows = @[]; check("no windows", [tabs() isEqual:@"ok"]);
    NSMutableArray *many = [NSMutableArray array];
    for (int i = 0; i < 300; i++) [many addObject:[NSString stringWithFormat:@"https://x.example/%d", i]];
    g_windows = @[@{ @"id" : @"1", @"mode" : @"normal", @"tabs" : many }]; check("at most 200", [tabs() componentsSeparatedByString:@"\n"].count == 201);
    g_send = errAEEventNotPermitted; check("a no is told", [tabs() isEqual:@"refused"]);
    g_send = errAETimeout; check("a browser that does not answer", [tabs() isEqual:@"none"]);
    g_send = noErr;
    double now = NSProcessInfo.processInfo.systemUptime;
    BOOL gone = NO;
    check("allowed", allowed(1, now + 5, &gone) && !gone);
    g_permit = procNotFound; check("gone meanwhile", !allowed(1, now + 5, &gone) && gone);
    g_permit = errAEEventNotPermitted; check("not allowed", !allowed(1, now + 5, &gone) && !gone);
    g_slow = 2; g_permit = noErr; check("nobody answers the question", !allowed(1, now + 0.5, &gone) && !gone && NSProcessInfo.processInfo.systemUptime - now < 1.5);
    check("which browsers", known_browser(@"com.google.Chrome") && known_browser(@"com.google.Chrome.canary") && known_browser(@"com.brave.Browser.beta") && known_browser(@"company.thebrowser.Browser") &&
        !known_browser(@"com.google.Chrome.app.abc") && !known_browser(@"com.google.Chromecast") && !known_browser(@"com.apple.Safari") && !known_browser(nil));
    uint8_t out[64];
    g_sent = 0;
    for (NSString *path in @[@"/System/Library/CoreServices/Finder.app", @"/not/there.app", @"relative", @""])
        check("not a browser that runs", vein_browser_tabs((const uint8_t *)path.UTF8String, strlen(path.UTF8String), out, 64) == 4 && memcmp(out, "none", 4) == 0);
    check("without room", vein_browser_tabs(NULL, 0, NULL, 0) == 4 && g_sent == 0);
}
#endif

int main(void) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    @autoreleasepool {
        [NSApplication sharedApplication].activationPolicy = NSApplicationActivationPolicyAccessory;
        [NSApp finishLaunching];
        checks();
    }
    return g_bad ? 1 : 0;
}
