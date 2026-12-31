// Which app is in front, told by the system. Every change is kept with its time until Vein reads it, because Vein may be asleep when it happens.
#import "vein_mac.h"
#include <string.h>
#include <time.h>
#include <unistd.h>

static NSMutableArray<NSString *> *g_front;
static NSString *g_front_last;
static NSMutableArray *g_front_watchers;
static bool g_dark_screen, g_locked, g_other_user;

static void note_front(void) {
    NSRunningApplication *app = NSWorkspace.sharedWorkspace.frontmostApplication;
    bool away = g_dark_screen || g_locked || g_other_user;
    NSString *name = (away || !app || app.processIdentifier == getpid()) ? @"" : (app.localizedName ?: @"");
    name = [[name componentsSeparatedByCharactersInSet:NSCharacterSet.controlCharacterSet] componentsJoinedByString:@" "];
    if (name.length > 100) name = [name substringWithRange:[name rangeOfComposedCharacterSequencesForRange:NSMakeRange(0, 100)]];
    if ([name isEqualToString:@"loginwindow"]) name = @"";
    if ([name isEqualToString:g_front_last]) return;
    g_front_last = name;
    if (g_front.count >= 64) [g_front removeObjectAtIndex:0];
    [g_front addObject:[NSString stringWithFormat:@"%lld\t%@", (long long)time(NULL), name]];
    vein_post(EV_FRONT);
}

static void hear_note(NSNotificationCenter *center, NSString *name, void (^change)(void)) {
    id token = [center addObserverForName:name object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note) { (void)note; if (change) change(); note_front(); }];
    [g_front_watchers addObject:@[center, token]];
}

int32_t vein_watch_front(uint32_t on) {
    @autoreleasepool {
        for (NSArray *pair in g_front_watchers) [(NSNotificationCenter *)pair[0] removeObserver:pair[1]];
        g_front_watchers = [NSMutableArray array];
        g_front = [NSMutableArray array];
        g_front_last = nil;
        g_dark_screen = g_locked = g_other_user = false;
        if (!on) return 1;
        NSNotificationCenter *desk = NSWorkspace.sharedWorkspace.notificationCenter;
        hear_note(desk, NSWorkspaceDidActivateApplicationNotification, nil);
        hear_note(desk, NSWorkspaceScreensDidSleepNotification, ^{ g_dark_screen = true; });
        hear_note(desk, NSWorkspaceScreensDidWakeNotification, ^{ g_dark_screen = false; });
        hear_note(desk, NSWorkspaceWillSleepNotification, ^{ g_dark_screen = true; });
        hear_note(desk, NSWorkspaceDidWakeNotification, ^{ g_dark_screen = false; });
        hear_note(desk, NSWorkspaceSessionDidResignActiveNotification, ^{ g_other_user = true; });
        hear_note(desk, NSWorkspaceSessionDidBecomeActiveNotification, ^{ g_other_user = false; });
        NSNotificationCenter *all = NSDistributedNotificationCenter.defaultCenter;
        hear_note(all, @"com.apple.screenIsLocked", ^{ g_locked = true; });
        hear_note(all, @"com.apple.screenIsUnlocked", ^{ g_locked = false; });
        note_front();
        return 1;
    }
}

uint64_t vein_front_take(uint8_t *out, uint64_t cap) {
    @autoreleasepool {
        NSData *all = [[g_front componentsJoinedByString:@"\n"] dataUsingEncoding:NSUTF8StringEncoding];
        if (all.length == 0) return 0;
        if (out && cap >= all.length) { memcpy(out, all.bytes, all.length); [g_front removeAllObjects]; }
        return all.length;
    }
}
