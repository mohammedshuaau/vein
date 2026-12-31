// Checks the native parts of the dashboard: which app is in front, and the text beside the icon. The icon is in the menu bar for a moment.
#include "../src/platform/mac/menu.m"
#include "../src/platform/mac/front.m"
#include <stdio.h>

static int g_told, g_bad;
void vein_post(uint32_t event) { if (event == EV_FRONT) g_told++; }

static void check(const char *name, bool ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", name); if (!ok) g_bad = 1; }

static NSString *take(void) {
    uint8_t room[8192];
    uint64_t n = vein_front_take(room, sizeof room);
    return n > 0 && n <= sizeof room ? [[NSString alloc] initWithBytes:room length:n encoding:NSUTF8StringEncoding] : @"";
}

static void rest(double seconds) { [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]]; }

int main(void) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        NSNotificationCenter *desk = NSWorkspace.sharedWorkspace.notificationCenter;
        check("nothing is told before it is asked for", [take() isEqualToString:@""]);
        check("it can be watched here", vein_watch_front(1) == 1 && g_told == 1);
        uint8_t small[2];
        check("too little room loses nothing", vein_front_take(small, sizeof small) > sizeof small);
        NSArray *parts = [take() componentsSeparatedByString:@"\t"];
        check("the app in front is told with its time", parts.count == 2 && llabs([parts[0] longLongValue] - (long long)time(NULL)) < 5);
        check("and only once", [take() isEqualToString:@""]);
        [desk postNotificationName:NSWorkspaceScreensDidSleepNotification object:NSWorkspace.sharedWorkspace];
        rest(0.1);
        NSString *dark = take();
        [desk postNotificationName:NSWorkspaceScreensDidWakeNotification object:NSWorkspace.sharedWorkspace];
        rest(0.1);
        // Without anything in front, which happens on a computer that nobody uses, both are empty and nothing changes.
        check("nobody is in front while the screen is off", [parts[1] length] == 0 || ([dark hasSuffix:@"\t"] && take().length > 0));
        vein_watch_front(0);
        g_told = 0;
        [desk postNotificationName:NSWorkspaceScreensDidSleepNotification object:NSWorkspace.sharedWorkspace];
        rest(0.1);
        check("switched off, nothing is watched", g_told == 0 && take().length == 0);
        check("without an icon there is no place for a text", vein_set_menu_text((const uint8_t *)"x", 1) == 0);
        vein_start();
        const char *text = "25 min · 3:00 PM tea";
        check("a text stands beside the icon", vein_set_menu_text((const uint8_t *)text, strlen(text)) == 1 && [g_menu.item.button.title hasSuffix:@"3:00 PM tea"] && g_menu.item.button.image != nil);
        check("and goes away again", vein_set_menu_text(NULL, 0) == 1 && g_menu.item.button.title.length == 0 && g_menu.item.length == NSSquareStatusItemLength);
        vein_set_menu_text((const uint8_t *)text, strlen(text));
        vein_set_menu_icon((const uint8_t *)"🌿", strlen("🌿"));
        check("a new icon leaves the text, and stands before it", [g_menu.item.button.title isEqualToString:@"🌿 25 min · 3:00 PM tea"]);
        vein_set_menu_text(NULL, 0);
        check("an icon of letters stays when the text goes", [g_menu.item.button.title isEqualToString:@"🌿"]);
        const char *lines = "h\tTickets\ni\tFirst & best\nt\tOnly words";
        NSMenu *menu = g_menu.item.menu;
        NSInteger before = menu.numberOfItems;
        check("lines of extensions stand first in the menu", vein_set_menu_lines((const uint8_t *)lines, strlen(lines), 7) == 1 && menu.numberOfItems == before + 4 && [[menu itemAtIndex:1].title isEqualToString:@"First & best"]);
        check("only those that do something can be chosen", [menu itemAtIndex:1].enabled && ![menu itemAtIndex:2].enabled && [menu itemAtIndex:4].enabled);
        [g_menu line:[menu itemAtIndex:1]];
        check("a choice tells which line of which list", vein_menu_picked() == 7 * 256 + 1);
        check("other lines take their place, and none leaves the menu as it was", vein_set_menu_lines((const uint8_t *)"i\tOne", 5, 8) == 1 && menu.numberOfItems == before + 2 && vein_set_menu_lines(NULL, 0, 9) == 1 && menu.numberOfItems == before);
        [NSStatusBar.systemStatusBar removeStatusItem:g_menu.item];
    }
    return g_bad;
}
