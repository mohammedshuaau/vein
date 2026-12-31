// Saves and restores real windows of this program itself. The adapter leaves its own process out and needs Accessibility for others,
// so both checks are answered by the probe. Everything else is the code that ships. A program moves its own windows on its main thread;
// Vein moves those of others from a worker, which this does not show.
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>

static BOOL allowed = YES;
static Boolean probe_trusted(void) { return allowed; }
static pid_t probe_pid(void) { return 0; }
#define AXIsProcessTrusted probe_trusted
#define getpid probe_pid
#include "../src/platform/mac/spaces.m"
#undef getpid

void vein_post(uint32_t event) { (void)event; }
NSWindow *panel_window(void) { return nil; }

static int bad;
static void check(const char *what, BOOL ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) bad = 1; }

static NSWindow *make_window(NSRect at) {
    NSWindow *window = [[NSWindow alloc] initWithContentRect:at styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskResizable backing:NSBackingStoreBuffered defer:NO];
    window.title = @"Vein test window";
    window.releasedWhenClosed = NO;
    [window orderBack:nil];
    return window;
}

static int32_t put(NSString *path, NSString *display, uint32_t begins, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    NSData *p = [path dataUsingEncoding:NSUTF8StringEncoding], *d = [display dataUsingEncoding:NSUTF8StringEncoding];
    return vein_place_setup(p.bytes, p.length, d.bytes, d.length, begins, x, y, w, h);
}

static BOOL is_at(NSWindow *window, double x, double y, double w, double h) {
    NSRect now = window.frame;
    NSRect part = NSScreen.screens.firstObject.visibleFrame;
    double left = now.origin.x - part.origin.x, top = NSMaxY(part) - NSMaxY(now);
    return fabs(left - x * part.size.width) < 3 && fabs(top - y * part.size.height) < 3 && fabs(now.size.width - w * part.size.width) < 3 && fabs(now.size.height - h * part.size.height) < 3;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    @autoreleasepool {
        [NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyRegular];
        NSWindow *one = make_window(NSMakeRect(100, 100, 400, 300)), *two = make_window(NSMakeRect(300, 200, 500, 300));
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{
            NSString *own = NSBundle.mainBundle.bundlePath, *main_name = display_name(NSScreen.screens.firstObject);
            uint64_t need = vein_list_setup(NULL, 0);
            NSMutableData *room = [NSMutableData dataWithLength:need + 4096];
            uint64_t got = vein_list_setup(room.mutableBytes, room.length);
            NSString *text = [[NSString alloc] initWithBytes:room.bytes length:got encoding:NSUTF8StringEncoding];
            int mine = 0;
            BOOL shape = text.length > 0, others = NO;
            for (NSString *line in [text componentsSeparatedByString:@"\n"]) {
                if (line.length == 0) continue;
                NSArray *f = [line componentsSeparatedByString:@"\t"];
                if (f.count != 7) { shape = NO; continue; }
                if ([f[0] isEqualToString:own] && [f[2] isEqualToString:main_name]) mine++;
                if ([f[0] hasSuffix:@"/Finder.app"]) others = YES;
            }
            check("every line has seven parts", shape);
            check("both windows are saved with their display", mine == 2);
            check("the file manager is left out", !others);
            // Which window is first is up to the system, so each is found by where it went.
            check("the first window moves", put(own, main_name, 1, 0, 0, 5000, 10000) == 1);
            check("the second window moves", put(own, main_name, 0, 5000, 2500, 4000, 5000) == 1);
            check("a window that has its place is not moved again", put(own, main_name, 0, 0, 0, 5000, 5000) == 0);
            check("both are exactly where they belong", (is_at(one, 0, 0, .5, 1) && is_at(two, .5, .25, .4, .5)) || (is_at(two, 0, 0, .5, 1) && is_at(one, .5, .25, .4, .5)));
            check("a display that is gone falls back to the main one", put(own, @"Nowhere", 1, 1000, 1000, 5000, 5000) == 1);
            check("an app that is not running is reported", put(@"/nowhere/None.app", main_name, 0, 0, 0, 5000, 5000) == 0);
            check("impossible places are refused", put(own, main_name, 0, 0, 0, 0, 5000) == 0 && put(own, main_name, 0, 20000, 0, 5000, 5000) == 0 && put(@"", main_name, 0, 0, 0, 1, 1) == 0);
            NSData *none = [@"/nowhere/None.app" dataUsingEncoding:NSUTF8StringEncoding];
            check("an app that is not running is not asked to quit", vein_quit_setup(none.bytes, none.length) == 0);
            allowed = NO;
            check("without permission nothing moves", put(own, main_name, 0, 0, 0, 5000, 5000) == -1);
            exit(bad);
        });
        [NSApp run];
    }
    return 1;
}
