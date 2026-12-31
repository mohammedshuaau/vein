// Checks how Vein reads another app (src/platform/mac/moment.m), with a window of its own as that app. No other app is looked at.
// `probe NUMBER PARTS` prints what one app tells, for trying by hand.
#import "../src/platform/mac/moment.m"
#include <stdio.h>
#include <stdlib.h>

static int g_bad;

uint32_t vein_media_stop(uint32_t how) { (void)how; return 0; }
uint32_t vein_reader_on(void) { return 0; }

static void check(const char *what, BOOL ok) { printf("%s  %s\n", ok ? "ok" : "NOT", what); if (!ok) g_bad++; }

static NSString *told(uint64_t ref, uint32_t parts) {
    static uint8_t out[1 << 20];
    uint64_t need = vein_moment(ref, parts, out, sizeof out);
    return need > sizeof out ? @"" : [[NSString alloc] initWithBytes:out length:need encoding:NSUTF8StringEncoding];
}

// The other app: a window behind all others, with a document and some selected text, or a selected password. It ends by itself.
static void be_the_app(NSString *file, BOOL secret) {
    NSApplication *app = NSApplication.sharedApplication;
    app.activationPolicy = NSApplicationActivationPolicyAccessory;
    NSWindow *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(40, 40, 260, 120) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    window.title = @"one\ttwo — Orchid";
    window.representedURL = [NSURL fileURLWithPath:file];
    NSTextView *text = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, 260, 120)];
    text.string = @"before chosen é\nwords\\ after";
    window.contentView = text;
    NSSecureTextField *field = [[NSSecureTextField alloc] initWithFrame:NSMakeRect(10, 40, 200, 24)];
    field.stringValue = @"made-up-password";
    if (secret) { window.contentView = [NSView new]; [window.contentView addSubview:field]; }
    [window makeFirstResponder:secret ? field : text];
    if (secret) [field selectText:nil];
    text.selectedRange = [text.string rangeOfString:@"chosen é\nwords\\"];
    [window orderBack:nil];
    [window makeMainWindow];
    [app performSelector:@selector(terminate:) withObject:nil afterDelay:30];
    [app run];
}

int main(int count, char **words) {
    @autoreleasepool {
        if (count == 3 && strncmp(words[1], "--app", 5) == 0) { be_the_app(@(words[2]), strcmp(words[1], "--app-secret") == 0); return 0; }
        if (count == 3) { puts(told(strtoull(words[1], NULL, 10), (uint32_t)atoi(words[2])).UTF8String); return 0; }
        if (!AXIsProcessTrusted()) { puts("The program that runs this may not look into other apps"); return 3; }
        NSString *file = [NSTemporaryDirectory() stringByAppendingPathComponent:@"vein probe é.txt"];
        [@"x" writeToFile:file atomically:YES encoding:NSUTF8StringEncoding error:nil];
        NSTask *other = [NSTask new];
        other.executableURL = [NSURL fileURLWithPath:@(words[0])];
        other.arguments = @[@"--app", file];
        [other launchAndReturnError:nil];
        uint64_t ref = (uint64_t)other.processIdentifier;
        NSString *window = @"";
        for (int i = 0; i < 50 && ![window containsString:@"Orchid"]; i++) { usleep(100000); window = told(ref, M_WINDOW); }
        check("a title stays on one line", [window containsString:@"title\tone\\ttwo — Orchid"]);
        check("a document is told as a path", [window containsString:@"/vein probe é.txt"] && ![window containsString:@"file:"]);
        check("the app is told with its number", [told(ref, M_APP) hasSuffix:[NSString stringWithFormat:@"\t%llu", ref]]);
        check("only what is asked for is told", ![told(ref, M_APP) containsString:@"title"]);
        NSString *text = told(ref, M_TEXT);
        check("selected text comes whole, and nothing around it", [text isEqualToString:@"text\tchosen é\\nwords\\\\"]);
        check("a window without files tells none", [told(ref, M_FILES) isEqualToString:@"count\t0"]);
        check("a window without tabs tells none", [told(ref, M_TABS) isEqualToString:@""]);
        check("a tab that is not there is not switched to", vein_moment_tab(ref, 0, (const uint8_t *)"x", 1) == 0);
        check("Vein never reads itself", vein_moment((uint64_t)getpid(), M_APP, NULL, 0) == 0);
        check("an app that ended tells nothing", vein_moment(99999999, M_APP | M_TEXT, NULL, 0) == 0 && vein_moment(1ull << 40, M_APP, NULL, 0) == 0);
        // An app that hangs: stopped, so that it answers nothing.
        kill(other.processIdentifier, SIGSTOP);
        NSDate *from = [NSDate date];
        NSString *late = told(ref, M_WINDOW | M_FILES | M_TABS | M_TEXT);
        double took = -from.timeIntervalSinceNow;
        check("an app that hangs is given up after a few seconds", took < 7.0);
        if (took >= 7.0) printf("it took %.1f s: %s\n", took, late.UTF8String);
        const uint32_t kinds[4] = { M_WINDOW, M_FILES, M_TEXT, M_TABS };
        BOOL slow = [late containsString:@"trouble\tslow"];
        for (int i = 0; i < 4; i++) slow = slow && [told(ref, kinds[i]) containsString:@"trouble\tslow"];
        check("and each question says that it hangs, not that there is nothing", slow);
        check("so does one of its tabs", vein_moment_tab(ref, 0, (const uint8_t *)"x", 1) == -3);
        kill(other.processIdentifier, SIGCONT);
        [other terminate];
        NSTask *third = [NSTask new];
        third.executableURL = other.executableURL;
        third.arguments = @[@"--app-secret", file];
        [third launchAndReturnError:nil];
        ref = (uint64_t)third.processIdentifier;
        window = @"";
        for (int i = 0; i < 50 && ![window containsString:@"Orchid"]; i++) { usleep(100000); window = told(ref, M_WINDOW); }
        id focus = part_of(CFBridgingRelease(AXUIElementCreateApplication(third.processIdentifier)), @"AXFocusedUIElement");
        check("the focus is in a field for passwords", [words_of(focus, @"AXSubrole") isEqualToString:@"AXSecureTextField"]);
        check("a field for passwords tells nothing", told(ref, M_TEXT).length == 0);
        [third terminate];
        [NSFileManager.defaultManager removeItemAtPath:file error:nil];
    }
    return g_bad ? 1 : 0;
}
