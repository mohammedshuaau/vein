// What is open and where, for saving a workspace, and putting windows back. Reading needs no permission, because it asks for
// places and never for window titles. Moving needs Accessibility.
#import "vein_mac.h"

enum { WHOLE = 10000, LINES_MAX = 128, LEAST_WIDE = 120, LEAST_HIGH = 80 };

// The usable part of a display, counted from the top left as windows are.
CGRect vein_usable_part(NSScreen *screen) {
    CGFloat top = NSScreen.screens.firstObject.frame.size.height;
    NSRect part = screen.visibleFrame;
    return CGRectMake(part.origin.x, top - NSMaxY(part), part.size.width, part.size.height);
}

// Two displays of the same kind have the same name, so the second from the left gets a number.
static NSString *display_name(NSScreen *screen) {
    NSString *name = [[screen.localizedName componentsSeparatedByCharactersInSet:NSCharacterSet.controlCharacterSet] componentsJoinedByString:@" "];
    NSUInteger before = 0;
    for (NSScreen *other in NSScreen.screens) {
        if (other == screen || ![other.localizedName isEqualToString:screen.localizedName]) continue;
        if (other.frame.origin.x < screen.frame.origin.x || (other.frame.origin.x == screen.frame.origin.x && other.frame.origin.y < screen.frame.origin.y)) before++;
    }
    if (name.length == 0) name = @"Display";
    return before == 0 ? name : [NSString stringWithFormat:@"%@ %lu", name, (unsigned long)before + 1];
}

NSScreen *vein_screen_under(CGRect window) {
    NSScreen *best = NSScreen.screens.firstObject;
    CGFloat most = 0;
    for (NSScreen *screen in NSScreen.screens) {
        CGRect both = CGRectIntersection(vein_usable_part(screen), window);
        CGFloat area = CGRectIsNull(both) ? 0 : both.size.width * both.size.height;
        if (area > most) { most = area; best = screen; }
    }
    return best;
}

static unsigned part_of(CGFloat value, CGFloat whole) {
    CGFloat part = whole <= 0 ? 0 : round(value / whole * WHOLE);
    return (unsigned)MAX(0, MIN(WHOLE, part));
}

static BOOL is_saved_app(NSRunningApplication *app) {
    if (app.activationPolicy != NSApplicationActivationPolicyRegular || app.processIdentifier == getpid()) return NO;
    if ([app.bundleIdentifier isEqualToString:@"com.apple.finder"] || [app.bundleIdentifier hasPrefix:@"app.vein.launcher"]) return NO;
    NSString *path = app.bundleURL.path;
    return path.length > 0 && [path rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location == NSNotFound;
}

uint64_t vein_list_setup(uint8_t *out, uint64_t cap) {
    @autoreleasepool {
        NSArray *windows = CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID));
        NSMutableString *text = [NSMutableString string];
        int lines = 0;
        for (NSRunningApplication *app in NSWorkspace.sharedWorkspace.runningApplications) {
            if (!is_saved_app(app) || lines >= LINES_MAX) continue;
            NSString *name = [[app.localizedName ?: @"App" componentsSeparatedByCharactersInSet:NSCharacterSet.controlCharacterSet] componentsJoinedByString:@" "];
            NSString *start = [NSString stringWithFormat:@"%@\t%@\t", app.bundleURL.path, name];
            BOOL any = NO;
            for (NSDictionary *info in windows) {
                if ([info[(id)kCGWindowOwnerPID] intValue] != app.processIdentifier || [info[(id)kCGWindowLayer] intValue] != 0 || lines >= LINES_MAX) continue;
                CGRect at;
                if (!CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)info[(id)kCGWindowBounds], &at)) continue;
                // Palettes, tooltips and invisible helpers are not part of a setup.
                if (at.size.width < LEAST_WIDE || at.size.height < LEAST_HIGH || [info[(id)kCGWindowAlpha] doubleValue] < 0.1) continue;
                NSScreen *screen = vein_screen_under(at);
                if (!screen) continue;
                CGRect part = vein_usable_part(screen);
                [text appendFormat:@"%@%@\t%u\t%u\t%u\t%u\n", start, display_name(screen), part_of(at.origin.x - part.origin.x, part.size.width),
                    part_of(at.origin.y - part.origin.y, part.size.height), part_of(at.size.width, part.size.width), part_of(at.size.height, part.size.height)];
                any = YES;
                lines++;
            }
            if (!any) { [text appendFormat:@"%@\t0\t0\t0\t0\n", start]; lines++; }
        }
        NSData *bytes = [text dataUsingEncoding:NSUTF8StringEncoding];
        if (out && bytes.length <= cap) memcpy(out, bytes.bytes, bytes.length);
        return bytes.length;
    }
}

static NSString *given(const uint8_t *bytes, uint64_t len) { return bytes && len > 0 && len < 4096 ? [[NSString alloc] initWithBytes:bytes length:(NSUInteger)len encoding:NSUTF8StringEncoding] : nil; }

static BOOL is_app_at(NSRunningApplication *app, NSURL *url) {
    return app.processIdentifier != getpid() && [vein_app_place(app.bundleURL) isEqualToString:vein_app_place(url)];
}

int32_t vein_quit_setup(const uint8_t *path, uint64_t path_len) {
    @autoreleasepool {
        NSString *bundle = given(path, path_len);
        if (!bundle) return 0;
        NSURL *url = [NSURL fileURLWithPath:bundle].URLByResolvingSymlinksInPath;
        int32_t done = 0;
        for (NSRunningApplication *app in NSWorkspace.sharedWorkspace.runningApplications) {
            if (!is_app_at(app, url) || !is_saved_app(app)) continue;
            BOOL asked = [app terminate];
            if (done != -1) done = asked ? 1 : -1;
        }
        return done;
    }
}

// Windows that have their place already, since the last call that began a new workspace. An app opens its windows one after the other, and each new one comes
// on top, so counting them anew would find the first one again.
static NSMutableArray *g_placed;

// The first window that saving would count and that has no place yet.
static AXUIElementRef copy_window(pid_t pid, NSArray *refused) {
    AXUIElementRef app = AXUIElementCreateApplication(pid);
    if (!app) return NULL;
    // An app that does not answer must not hold up the others.
    AXUIElementSetMessagingTimeout(app, 1.0f);
    CFTypeRef list = NULL;
    AXUIElementRef found = NULL;
    if (AXUIElementCopyAttributeValue(app, kAXWindowsAttribute, &list) == kAXErrorSuccess && list) {
        for (id each in (__bridge NSArray *)list) {
            AXUIElementRef window = (__bridge AXUIElementRef)each;
            // The time counts for one element only.
            AXUIElementSetMessagingTimeout(window, 1.0f);
            CFTypeRef size = NULL, hidden = NULL;
            CGSize now = CGSizeZero;
            BOOL plain = AXUIElementCopyAttributeValue(window, kAXSizeAttribute, &size) == kAXErrorSuccess && size && AXValueGetValue(size, kAXValueCGSizeType, &now);
            if (size) CFRelease(size);
            if (AXUIElementCopyAttributeValue(window, kAXMinimizedAttribute, &hidden) == kAXErrorSuccess && hidden) plain = plain && !CFEqual(hidden, kCFBooleanTrue);
            if (hidden) CFRelease(hidden);
            plain = plain && now.width >= LEAST_WIDE && now.height >= LEAST_HIGH;
            if (plain && ![g_placed containsObject:each] && ![refused containsObject:each]) { found = (AXUIElementRef)CFRetain(window); break; }
        }
    }
    if (list) CFRelease(list);
    CFRelease(app);
    return found;
}

BOOL vein_move_window(AXUIElementRef window, CGRect to) {
    AXValueRef origin = AXValueCreate(kAXValueCGPointType, &to.origin), size = AXValueCreate(kAXValueCGSizeType, &to.size);
    // Size, place, size: a window that comes from a larger display would otherwise be cut to the old one.
    AXUIElementSetAttributeValue(window, kAXSizeAttribute, size);
    BOOL moved = AXUIElementSetAttributeValue(window, kAXPositionAttribute, origin) == kAXErrorSuccess;
    AXUIElementSetAttributeValue(window, kAXSizeAttribute, size);
    if (origin) CFRelease(origin);
    if (size) CFRelease(size);
    return moved;
}

int32_t vein_place_setup(const uint8_t *path, uint64_t path_len, const uint8_t *display, uint64_t display_len, uint32_t begins, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    @autoreleasepool {
        if (!AXIsProcessTrusted()) return -1;
        if (begins || !g_placed) g_placed = [NSMutableArray array];
        NSString *bundle = given(path, path_len), *wanted = given(display, display_len);
        if (!bundle || x > WHOLE || y > WHOLE || w == 0 || w > WHOLE || h == 0 || h > WHOLE) return 0;
        NSURL *url = [NSURL fileURLWithPath:bundle].URLByResolvingSymlinksInPath;
        NSScreen *screen = NSScreen.screens.firstObject;
        for (NSScreen *each in NSScreen.screens) { if ([display_name(each) isEqualToString:wanted]) screen = each; }
        if (!screen) return 0;
        CGRect part = vein_usable_part(screen);
        CGRect to = CGRectMake(part.origin.x + part.size.width * x / WHOLE, part.origin.y + part.size.height * y / WHOLE, part.size.width * w / WHOLE, part.size.height * h / WHOLE);
        for (NSRunningApplication *app in NSWorkspace.sharedWorkspace.runningApplications) {
            if (!is_app_at(app, url)) continue;
            // A window that cannot be moved leaves its place to the next one.
            NSMutableArray *refused = [NSMutableArray array];
            for (AXUIElementRef window; (window = copy_window(app.processIdentifier, refused)) != NULL;) {
                BOOL moved = vein_move_window(window, to);
                [moved ? g_placed : refused addObject:(__bridge id)window];
                CFRelease(window);
                if (moved) return 1;
            }
            return 0;
        }
        return 0;
    }
}
