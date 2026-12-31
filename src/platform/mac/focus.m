// Event-driven macOS Focus Mode app hiding (zero polling, zero admin password).
#import "vein_mac.h"
#include <string.h>

static NSArray<NSString *> *g_focus_apps = nil;
static id g_focus_obs = nil;
static char g_blocked_name[256];
static size_t g_blocked_len = 0;

static BOOL is_protected_app(NSRunningApplication *app) {
    if (!app) return YES;
    if (app.processIdentifier == NSProcessInfo.processInfo.processIdentifier) return YES;
    NSString *bid = (app.bundleIdentifier ?: @"").lowercaseString;
    if ([bid isEqualToString:@"app.vein.launcher"] || [bid isEqualToString:@"com.apple.finder"] ||
        [bid isEqualToString:@"com.apple.systempreferences"] || [bid isEqualToString:@"com.apple.loginwindow"]) {
        return YES;
    }
    NSString *name = (app.localizedName ?: @"").lowercaseString;
    return [name isEqualToString:@"vein"] || [name isEqualToString:@"finder"] ||
           [name isEqualToString:@"system settings"] || [name isEqualToString:@"windowserver"] ||
           [name isEqualToString:@"loginwindow"];
}

static BOOL matches_focus_block(NSRunningApplication *app) {
    if (!g_focus_apps || g_focus_apps.count == 0 || is_protected_app(app)) return NO;
    NSString *name = (app.localizedName ?: @"").lowercaseString;
    NSString *bid = (app.bundleIdentifier ?: @"").lowercaseString;
    for (NSString *entry in g_focus_apps) {
        if (entry.length == 0) continue;
        if ([name isEqualToString:entry] || [name containsString:entry] ||
            (bid.length > 0 && [bid containsString:entry])) {
            return YES;
        }
    }
    return NO;
}

static void enforce_focus_on(NSRunningApplication *app) {
    if (!matches_focus_block(app)) return;
    [app hide];
    NSString *label = app.localizedName.length > 0 ? app.localizedName : @"App";
    NSData *utf8 = [label dataUsingEncoding:NSUTF8StringEncoding];
    size_t n = utf8.length < sizeof(g_blocked_name) ? utf8.length : sizeof(g_blocked_name);
    if (n > 0) memcpy(g_blocked_name, utf8.bytes, n);
    g_blocked_len = n;
    vein_post(EV_FOCUS);
}

int32_t vein_focus_apps(const uint8_t *names, size_t len) {
    NSNotificationCenter *nc = NSWorkspace.sharedWorkspace.notificationCenter;
    if (!names || len == 0) {
        if (g_focus_obs) {
            [nc removeObserver:g_focus_obs];
            g_focus_obs = nil;
        }
        g_focus_apps = nil;
        g_blocked_len = 0;
        return 1;
    }
    NSString *raw = [[NSString alloc] initWithBytes:names length:len encoding:NSUTF8StringEncoding];
    NSMutableArray<NSString *> *list = [NSMutableArray array];
    for (NSString *line in [raw componentsSeparatedByString:@"\n"]) {
        NSString *clean = [line stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].lowercaseString;
        if (clean.length > 0 && list.count < 200) [list addObject:clean];
    }
    if (list.count == 0) {
        if (g_focus_obs) {
            [nc removeObserver:g_focus_obs];
            g_focus_obs = nil;
        }
        g_focus_apps = nil;
        return 1;
    }
    g_focus_apps = [list copy];
    if (!g_focus_obs) {
        g_focus_obs = [nc addObserverForName:NSWorkspaceDidActivateApplicationNotification
                                      object:nil
                                       queue:NSOperationQueue.mainQueue
                                  usingBlock:^(NSNotification *note) {
            NSRunningApplication *app = note.userInfo[NSWorkspaceApplicationKey];
            enforce_focus_on(app);
        }];
    }
    enforce_focus_on(NSWorkspace.sharedWorkspace.frontmostApplication);
    return 1;
}

uint64_t vein_focus_blocked_name(uint8_t *out, size_t out_len) {
    if (out && out_len >= g_blocked_len && g_blocked_len > 0) {
        memcpy(out, g_blocked_name, g_blocked_len);
    }
    return (uint64_t)g_blocked_len;
}
