// Window management, window switcher (`WIN-15`), menu bar search (`WIN-16`), and frontmost app (`SNIP-09`) on macOS.
#import "vein_mac.h"

enum {
    WIN_LEFT = 1, WIN_RIGHT = 2, WIN_TOP = 3, WIN_BOTTOM = 4,
    WIN_FIRST_THIRD = 5, WIN_CENTER_THIRD = 6, WIN_LAST_THIRD = 7,
    WIN_FIRST_TWO_THIRDS = 8, WIN_LAST_TWO_THIRDS = 9,
    WIN_TOP_LEFT = 10, WIN_TOP_RIGHT = 11, WIN_BOTTOM_LEFT = 12, WIN_BOTTOM_RIGHT = 13,
    WIN_MAXIMIZE = 14, WIN_CENTER = 15, WIN_RESTORE = 16,
    WIN_NEXT_DISPLAY = 17, WIN_GROW = 18, WIN_SHRINK = 19
};

// More than this is no list any more that somebody looks through.
enum { WINDOWS_MAX = 64, MENU_ITEMS_MAX = 400 };

// The window that was moved last, and where it was.
static AXUIElementRef g_prev_window;
static CGRect g_prev_frame;

// An app that hangs must not hold Vein. The system counts this for each element by itself and otherwise waits several seconds. Together the questions of one
// piece of work get this long: an app has hundreds of menu items, and could answer each of them late.
static const double kWorkSeconds = 6;
static _Thread_local double t_until;

static void begin_work(void) { t_until = NSProcessInfo.processInfo.systemUptime + kWorkSeconds; }

static AXError ask(AXUIElementRef element, CFStringRef name, CFTypeRef *value) {
    if (NSProcessInfo.processInfo.systemUptime > t_until) return kAXErrorCannotComplete;
    AXUIElementSetMessagingTimeout(element, 1.0f);
    return AXUIElementCopyAttributeValue(element, name, value);
}

static void remember(AXUIElementRef window, CGRect frame) {
    if (g_prev_window) CFRelease(g_prev_window);
    g_prev_window = (AXUIElementRef)CFRetain(window);
    g_prev_frame = frame;
}

static BOOL get_win_rect(AXUIElementRef win, CGRect *out) {
    CFTypeRef posVal = NULL, sizeVal = NULL;
    if (ask(win, kAXPositionAttribute, &posVal) != kAXErrorSuccess) return NO;
    if (ask(win, kAXSizeAttribute, &sizeVal) != kAXErrorSuccess) {
        if (posVal) CFRelease(posVal);
        return NO;
    }
    CGPoint p = CGPointZero; CGSize sz = CGSizeZero;
    BOOL ok = AXValueGetValue((AXValueRef)posVal, kAXValueCGPointType, &p)
           && AXValueGetValue((AXValueRef)sizeVal, kAXValueCGSizeType, &sz);
    CFRelease(posVal); CFRelease(sizeVal);
    if (ok) *out = CGRectMake(p.x, p.y, sz.width, sz.height);
    return ok;
}

static CGRect inset_gap(CGRect r, CGFloat gap) {
    if (gap <= 0.0 || r.size.width <= gap * 2.0 + 40.0 || r.size.height <= gap * 2.0 + 40.0) return r;
    return CGRectMake(r.origin.x + gap, r.origin.y + gap, r.size.width - gap * 2.0, r.size.height - gap * 2.0);
}

static uint64_t copy_nsstring_out(NSString *s, uint8_t *out, uint64_t cap) {
    if (!s) return 0;
    NSData *d = [s dataUsingEncoding:NSUTF8StringEncoding];
    if (!d) return 0;
    uint64_t n = (uint64_t)d.length;
    if (out && cap > 0) memcpy(out, d.bytes, (size_t)(n < cap ? n : cap));
    return n;
}

static NSString *clean_field(NSString *s) {
    if (!s) return @"";
    NSString *a = [s stringByReplacingOccurrencesOfString:@"\t" withString:@" "];
    a = [a stringByReplacingOccurrencesOfString:@"\n" withString:@" "];
    return [a stringByReplacingOccurrencesOfString:@"\r" withString:@" "];
}

int32_t vein_window_place(uint32_t packed) {
    @autoreleasepool {
        begin_work();
        if (!AXIsProcessTrusted()) return -1;
        uint32_t action = packed & 0xFFFFu;
        CGFloat gap = (CGFloat)((packed >> 16) & 0xFFu);
        if (gap > 48.0) gap = 48.0;
        NSRunningApplication *app = NSWorkspace.sharedWorkspace.frontmostApplication;
        if (!app || app.processIdentifier == getpid()) return 0;
        AXUIElementRef axApp = AXUIElementCreateApplication(app.processIdentifier);
        if (!axApp) return 0;
        CFTypeRef winRef = NULL;
        AXError err = ask(axApp, kAXFocusedWindowAttribute, &winRef);
        CFRelease(axApp);
        if (err != kAXErrorSuccess || !winRef) return 0;
        AXUIElementRef win = (AXUIElementRef)winRef;
        CGRect cur;
        if (!get_win_rect(win, &cur)) { CFRelease(win); return 0; }
        NSScreen *scr = vein_screen_under(cur);
        if (!scr) { CFRelease(win); return 0; }
        CGRect vf = vein_usable_part(scr);
        CGRect dst = cur;
        if (action == WIN_RESTORE) {
            if (!g_prev_window || !CFEqual(g_prev_window, win)) { CFRelease(win); return -2; }
            dst = g_prev_frame;
        } else if (action == WIN_NEXT_DISPLAY) {
            NSArray<NSScreen *> *all = NSScreen.screens;
            if (all.count < 2) { CFRelease(win); return -3; }
            remember(win, cur);
            NSUInteger idx = [all indexOfObject:scr];
            NSScreen *next = all[(idx + 1) % all.count];
            CGRect nf = vein_usable_part(next);
            CGFloat nw = MIN(cur.size.width, nf.size.width), nh = MIN(cur.size.height, nf.size.height);
            dst = CGRectMake(nf.origin.x + (nf.size.width - nw) / 2.0, nf.origin.y + (nf.size.height - nh) / 2.0, nw, nh);
        } else {
            remember(win, cur);
            CGFloat hw = vf.size.width / 2.0, hh = vf.size.height / 2.0, tw = vf.size.width / 3.0;
            BOOL apply_gap = YES;
            switch (action) {
                case WIN_LEFT: dst = CGRectMake(vf.origin.x, vf.origin.y, hw, vf.size.height); break;
                case WIN_RIGHT: dst = CGRectMake(vf.origin.x + hw, vf.origin.y, hw, vf.size.height); break;
                case WIN_TOP: dst = CGRectMake(vf.origin.x, vf.origin.y, vf.size.width, hh); break;
                case WIN_BOTTOM: dst = CGRectMake(vf.origin.x, vf.origin.y + hh, vf.size.width, hh); break;
                case WIN_FIRST_THIRD: dst = CGRectMake(vf.origin.x, vf.origin.y, tw, vf.size.height); break;
                case WIN_CENTER_THIRD: dst = CGRectMake(vf.origin.x + tw, vf.origin.y, tw, vf.size.height); break;
                case WIN_LAST_THIRD: dst = CGRectMake(vf.origin.x + tw * 2.0, vf.origin.y, vf.size.width - tw * 2.0, vf.size.height); break;
                case WIN_FIRST_TWO_THIRDS: dst = CGRectMake(vf.origin.x, vf.origin.y, tw * 2.0, vf.size.height); break;
                case WIN_LAST_TWO_THIRDS: dst = CGRectMake(vf.origin.x + tw, vf.origin.y, vf.size.width - tw, vf.size.height); break;
                case WIN_TOP_LEFT: dst = CGRectMake(vf.origin.x, vf.origin.y, hw, hh); break;
                case WIN_TOP_RIGHT: dst = CGRectMake(vf.origin.x + hw, vf.origin.y, hw, hh); break;
                case WIN_BOTTOM_LEFT: dst = CGRectMake(vf.origin.x, vf.origin.y + hh, hw, hh); break;
                case WIN_BOTTOM_RIGHT: dst = CGRectMake(vf.origin.x + hw, vf.origin.y + hh, hw, hh); break;
                case WIN_MAXIMIZE: dst = vf; break;
                case WIN_CENTER: {
                    apply_gap = NO;
                    CGFloat cw = MIN(cur.size.width, vf.size.width), ch = MIN(cur.size.height, vf.size.height);
                    dst = CGRectMake(vf.origin.x + (vf.size.width - cw) / 2.0, vf.origin.y + (vf.size.height - ch) / 2.0, cw, ch);
                    break;
                }
                case WIN_GROW:
                case WIN_SHRINK: {
                    apply_gap = NO;
                    CGFloat sc = action == WIN_GROW ? 1.1 : 0.9;
                    CGFloat nw = MAX(MIN(320.0, vf.size.width), MIN(cur.size.width * sc, vf.size.width));
                    CGFloat nh = MAX(MIN(240.0, vf.size.height), MIN(cur.size.height * sc, vf.size.height));
                    CGFloat nx = MAX(vf.origin.x, MIN(cur.origin.x + (cur.size.width - nw) / 2.0, vf.origin.x + vf.size.width - nw));
                    CGFloat ny = MAX(vf.origin.y, MIN(cur.origin.y + (cur.size.height - nh) / 2.0, vf.origin.y + vf.size.height - nh));
                    dst = CGRectMake(nx, ny, nw, nh);
                    break;
                }
                default: apply_gap = NO; break;
            }
            if (apply_gap && gap > 0.0) dst = inset_gap(dst, gap);
        }
        BOOL ok = vein_move_window(win, dst);
        CFRelease(win);
        return ok ? 1 : 0;
    }
}

int32_t vein_window_place_rect(uint32_t x_bp, uint32_t y_bp, uint32_t w_bp, uint32_t h_bp, uint32_t gap_px) {
    @autoreleasepool {
        begin_work();
        if (!AXIsProcessTrusted()) return -1;
        if (w_bp == 0 || h_bp == 0 || x_bp > 10000 || y_bp > 10000 || w_bp > 10000 || h_bp > 10000) return 0;
        NSRunningApplication *app = NSWorkspace.sharedWorkspace.frontmostApplication;
        if (!app || app.processIdentifier == getpid()) return 0;
        AXUIElementRef axApp = AXUIElementCreateApplication(app.processIdentifier);
        if (!axApp) return 0;
        CFTypeRef winRef = NULL;
        AXError err = ask(axApp, kAXFocusedWindowAttribute, &winRef);
        CFRelease(axApp);
        if (err != kAXErrorSuccess || !winRef) return 0;
        AXUIElementRef win = (AXUIElementRef)winRef;
        CGRect cur;
        if (!get_win_rect(win, &cur)) { CFRelease(win); return 0; }
        NSScreen *scr = vein_screen_under(cur);
        if (!scr) { CFRelease(win); return 0; }
        CGRect vf = vein_usable_part(scr);
        remember(win, cur);
        CGRect dst = CGRectMake(
            vf.origin.x + vf.size.width * ((CGFloat)x_bp / 10000.0),
            vf.origin.y + vf.size.height * ((CGFloat)y_bp / 10000.0),
            vf.size.width * ((CGFloat)w_bp / 10000.0),
            vf.size.height * ((CGFloat)h_bp / 10000.0));
        if (gap_px > 0) dst = inset_gap(dst, (CGFloat)(gap_px > 48 ? 48 : gap_px));
        BOOL ok = vein_move_window(win, dst);
        CFRelease(win);
        return ok ? 1 : 0;
    }
}

// What a window is called, or its app when it has no name.
static NSString *window_title(AXUIElementRef window, NSRunningApplication *app) {
    CFTypeRef told = NULL;
    NSString *title = @"";
    if (ask(window, kAXTitleAttribute, &told) == kAXErrorSuccess && told) {
        if (CFGetTypeID(told) == CFStringGetTypeID()) title = [(__bridge NSString *)told copy];
        CFRelease(told);
    }
    return title.length ? title : (app.localizedName ?: @"Window");
}

uint64_t vein_list_windows(uint8_t *out, uint64_t cap) {
    @autoreleasepool {
        begin_work();
        NSMutableString *buf = [NSMutableString string];
        pid_t me = getpid();
        int count = 0;
        if (AXIsProcessTrusted()) {
            for (NSRunningApplication *app in NSWorkspace.sharedWorkspace.runningApplications) {
                if (count >= WINDOWS_MAX) break;
                if (app.activationPolicy != NSApplicationActivationPolicyRegular || app.processIdentifier == me) continue;
                AXUIElementRef axApp = AXUIElementCreateApplication(app.processIdentifier);
                if (!axApp) continue;
                CFTypeRef winsRef = NULL;
                if (ask(axApp, kAXWindowsAttribute, &winsRef) == kAXErrorSuccess && winsRef) {
                    NSArray *wins = (__bridge NSArray *)winsRef;
                    for (NSUInteger i = 0; i < wins.count && count < WINDOWS_MAX; i++) {
                        AXUIElementRef w = (__bridge AXUIElementRef)wins[i];
                        NSString *title = window_title(w, app);
                        [buf appendFormat:@"%d:%lu:%lu\t%@\t%@\n", app.processIdentifier, (unsigned long)i, (unsigned long)title.hash,
                            clean_field(app.localizedName ?: @""), clean_field(title)];
                        count++;
                    }
                    CFRelease(winsRef);
                }
                CFRelease(axApp);
            }
        }
        if (count == 0) {
            CFArrayRef list = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID);
            if (list) {
                for (NSDictionary *info in (__bridge NSArray *)list) {
                    if (count >= WINDOWS_MAX) break;
                    NSNumber *layer = info[(id)kCGWindowLayer];
                    if (layer.intValue != 0) continue;
                    pid_t pid = [info[(id)kCGWindowOwnerPID] intValue];
                    if (pid == me) continue;
                    NSString *owner = info[(id)kCGWindowOwnerName] ?: @"";
                    NSString *name = info[(id)kCGWindowName] ?: owner;
                    if (owner.length == 0) continue;
                    [buf appendFormat:@"%d:0\t%@\t%@\n", pid, clean_field(owner), clean_field(name.length ? name : owner)];
                    count++;
                }
                CFRelease(list);
            }
        }
        return copy_nsstring_out(buf, out, cap);
    }
}

int32_t vein_focus_window(const uint8_t *wid, uint64_t len) {
    @autoreleasepool {
        begin_work();
        if (!wid || len == 0 || len > 64) return 0;
        NSString *s = [[NSString alloc] initWithBytes:wid length:(NSUInteger)len encoding:NSUTF8StringEncoding];
        NSArray<NSString *> *parts = [s componentsSeparatedByString:@":"];
        pid_t pid = (pid_t)[parts.firstObject intValue];
        NSUInteger idx = parts.count > 1 ? (NSUInteger)[parts[1] integerValue] : 0;
        if (pid <= 0) return 0;
        NSRunningApplication *app = [NSRunningApplication runningApplicationWithProcessIdentifier:pid];
        if (!app) return 0;
        BOOL ok = [app activateWithOptions:0];
        if (AXIsProcessTrusted()) {
            AXUIElementRef axApp = AXUIElementCreateApplication(pid);
            if (axApp) {
                CFTypeRef winsRef = NULL;
                if (ask(axApp, kAXWindowsAttribute, &winsRef) == kAXErrorSuccess && winsRef) {
                    NSArray *wins = (__bridge NSArray *)winsRef;
                    // Windows come and go after the list was made, so the title decides. Its place counts when the title changed meanwhile.
                    unsigned long long want = parts.count > 2 ? strtoull(parts[2].UTF8String, NULL, 10) : 0;
                    BOOL same = !want || (idx < wins.count && window_title((__bridge AXUIElementRef)wins[idx], app).hash == want);
                    for (NSUInteger i = 0; !same && i < wins.count; i++)
                        if (window_title((__bridge AXUIElementRef)wins[i], app).hash == want) { idx = i; same = YES; }
                    if (idx >= wins.count) ok = NO;
                    else {
                        AXUIElementRef w = (__bridge AXUIElementRef)wins[idx];
                        AXUIElementSetMessagingTimeout(w, 1.0f);
                        AXUIElementSetAttributeValue(w, kAXMinimizedAttribute, kCFBooleanFalse);
                        AXUIElementSetAttributeValue(w, kAXMainAttribute, kCFBooleanTrue);
                        AXUIElementPerformAction(w, kAXRaiseAction);
                    }
                    CFRelease(winsRef);
                }
                CFRelease(axApp);
            }
        }
        return ok ? 1 : 0;
    }
}

static void collect_ax_menus(AXUIElementRef elem, NSString *prefix, int depth, NSMutableString *buf, int *count) {
    if (depth > 3 || *count >= MENU_ITEMS_MAX) return;
    CFTypeRef kidsRef = NULL;
    if (ask(elem, kAXChildrenAttribute, &kidsRef) != kAXErrorSuccess || !kidsRef) return;
    NSArray *kids = (__bridge NSArray *)kidsRef;
    for (id obj in kids) {
        if (*count >= MENU_ITEMS_MAX) break;
        AXUIElementRef item = (__bridge AXUIElementRef)obj;
        CFTypeRef enRef = NULL;
        BOOL enabled = YES;
        if (ask(item, kAXEnabledAttribute, &enRef) == kAXErrorSuccess && enRef) {
            if (CFGetTypeID(enRef) == CFBooleanGetTypeID()) enabled = CFBooleanGetValue((CFBooleanRef)enRef);
            CFRelease(enRef);
        }
        if (!enabled) continue;
        CFTypeRef titleRef = NULL;
        NSString *title = @"";
        if (ask(item, kAXTitleAttribute, &titleRef) == kAXErrorSuccess && titleRef) {
            if (CFGetTypeID(titleRef) == CFStringGetTypeID()) title = (__bridge NSString *)titleRef;
            CFRelease(titleRef);
        }
        if (depth == 0 && ([title isEqualToString:@"Apple"] || title.length == 0)) continue;
        NSString *path = title.length > 0 ? (prefix.length > 0 ? [NSString stringWithFormat:@"%@ > %@", prefix, clean_field(title)] : clean_field(title)) : prefix;
        CFTypeRef subRef = NULL;
        BOOL hasSub = NO;
        if (ask(item, kAXChildrenAttribute, &subRef) == kAXErrorSuccess && subRef) {
            NSArray *sub = (__bridge NSArray *)subRef;
            if (sub.count > 0) {
                hasSub = YES;
                collect_ax_menus((__bridge AXUIElementRef)sub[0], path, depth + 1, buf, count);
            }
            CFRelease(subRef);
        }
        if (!hasSub && depth >= 1 && title.length > 0) {
            [buf appendFormat:@"%@\t\n", path];
            (*count)++;
        }
    }
    CFRelease(kidsRef);
}

static BOOL press_ax_menu(AXUIElementRef elem, NSArray<NSString *> *parts, NSUInteger idx) {
    if (idx >= parts.count) return NO;
    CFTypeRef kidsRef = NULL;
    if (ask(elem, kAXChildrenAttribute, &kidsRef) != kAXErrorSuccess || !kidsRef) return NO;
    NSArray *kids = (__bridge NSArray *)kidsRef;
    BOOL done = NO;
    for (id obj in kids) {
        AXUIElementRef item = (__bridge AXUIElementRef)obj;
        CFTypeRef titleRef = NULL;
        NSString *title = @"";
        if (ask(item, kAXTitleAttribute, &titleRef) == kAXErrorSuccess && titleRef) {
            if (CFGetTypeID(titleRef) == CFStringGetTypeID()) title = clean_field((__bridge NSString *)titleRef);
            CFRelease(titleRef);
        }
        if (![title isEqualToString:parts[idx]]) continue;
        if (idx + 1 == parts.count) {
            // An app that opens a dialog answers only when that is closed. It has got the press all the same.
            AXError said = AXUIElementPerformAction(item, kAXPressAction);
            done = said == kAXErrorSuccess || said == kAXErrorCannotComplete;
            break;
        }
        CFTypeRef subRef = NULL;
        if (ask(item, kAXChildrenAttribute, &subRef) == kAXErrorSuccess && subRef) {
            NSArray *sub = (__bridge NSArray *)subRef;
            if (sub.count > 0) done = press_ax_menu((__bridge AXUIElementRef)sub[0], parts, idx + 1);
            CFRelease(subRef);
        }
        if (done) break;
    }
    CFRelease(kidsRef);
    return done;
}

uint64_t vein_list_menus(uint8_t *out, uint64_t cap) {
    @autoreleasepool {
        begin_work();
        if (!AXIsProcessTrusted()) return 0;
        NSRunningApplication *app = NSWorkspace.sharedWorkspace.frontmostApplication;
        if (!app || app.processIdentifier == getpid()) return 0;
        AXUIElementRef axApp = AXUIElementCreateApplication(app.processIdentifier);
        if (!axApp) return 0;
        CFTypeRef barRef = NULL;
        NSMutableString *buf = [NSMutableString string];
        int count = 0;
        if (ask(axApp, kAXMenuBarAttribute, &barRef) == kAXErrorSuccess && barRef) {
            collect_ax_menus((AXUIElementRef)barRef, @"", 0, buf, &count);
            CFRelease(barRef);
        }
        CFRelease(axApp);
        return copy_nsstring_out(buf, out, cap);
    }
}

int32_t vein_click_menu(const uint8_t *path, uint64_t len) {
    @autoreleasepool {
        begin_work();
        if (!AXIsProcessTrusted() || !path || len == 0 || len > 512) return 0;
        NSRunningApplication *app = NSWorkspace.sharedWorkspace.frontmostApplication;
        if (!app || app.processIdentifier == getpid()) return 0;
        NSString *s = [[NSString alloc] initWithBytes:path length:(NSUInteger)len encoding:NSUTF8StringEncoding];
        NSArray<NSString *> *parts = [s componentsSeparatedByString:@" > "];
        if (parts.count < 2) return 0;
        AXUIElementRef axApp = AXUIElementCreateApplication(app.processIdentifier);
        if (!axApp) return 0;
        CFTypeRef barRef = NULL;
        BOOL ok = NO;
        if (ask(axApp, kAXMenuBarAttribute, &barRef) == kAXErrorSuccess && barRef) {
            ok = press_ax_menu((AXUIElementRef)barRef, parts, 0);
            CFRelease(barRef);
        }
        CFRelease(axApp);
        return ok ? 1 : 0;
    }
}

uint64_t vein_front_app(uint8_t *out, uint64_t cap) {
    @autoreleasepool {
        NSRunningApplication *app = NSWorkspace.sharedWorkspace.frontmostApplication;
        if (!app || app.processIdentifier == getpid()) return 0;
        NSString *line = [NSString stringWithFormat:@"%@\t%@", clean_field(app.localizedName ?: @""), clean_field(app.bundleIdentifier ?: @"")];
        return copy_nsstring_out(line, out, cap);
    }
}
