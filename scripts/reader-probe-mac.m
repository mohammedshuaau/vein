// Reads Vein as a screen reader does, from outside: `reader-probe PID SECONDS`. Prints every announcement as it comes, and at the end the
// tree of each window, a line each: depth, role, name, value, state. It looks only at the process it is given.
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#include <stdio.h>
#include <stdlib.h>

static NSString *text_of(AXUIElementRef el, CFStringRef name) {
    CFTypeRef got = NULL;
    if (AXUIElementCopyAttributeValue(el, name, &got) != kAXErrorSuccess || !got) return @"";
    NSString *said = [NSString stringWithFormat:@"%@", (__bridge id)got];
    CFRelease(got);
    return [said stringByReplacingOccurrencesOfString:@"\n" withString:@"\\n"];
}

static void walk(AXUIElementRef el, int depth) {
    if (depth > 60) return;
    NSString *title = text_of(el, kAXTitleAttribute), *label = text_of(el, kAXDescriptionAttribute);
    BOOL chosen = [text_of(el, kAXSelectedAttribute) isEqualToString:@"1"], focused = [text_of(el, kAXFocusedAttribute) isEqualToString:@"1"];
    printf("%d\t%s\t%s\t%s\t%s%s\n", depth, text_of(el, kAXRoleAttribute).UTF8String, (title.length ? title : label).UTF8String,
           text_of(el, kAXValueAttribute).UTF8String, chosen ? "selected " : "", focused ? "focused" : "");
    CFTypeRef kids = NULL;
    if (AXUIElementCopyAttributeValue(el, kAXChildrenAttribute, &kids) != kAXErrorSuccess || !kids) return;
    for (id kid in (__bridge NSArray *)kids) walk((__bridge AXUIElementRef)kid, depth + 1);
    CFRelease(kids);
}

static void heard(AXObserverRef who, AXUIElementRef el, CFStringRef what, CFDictionaryRef info, void *own) {
    (void)who; (void)el; (void)what; (void)own;
    NSDictionary *told = (__bridge NSDictionary *)info;
    printf("said\t%s\t%s\n", [NSString stringWithFormat:@"%@", told[NSAccessibilityPriorityKey]].UTF8String, [told[NSAccessibilityAnnouncementKey] UTF8String]);
    fflush(stdout);
}

int main(int count, char **words) {
    @autoreleasepool {
        if (count < 3) return 2;
        if (!AXIsProcessTrusted()) { puts("The program that runs this may not read other apps"); return 3; }
        pid_t pid = (pid_t)atoi(words[1]);
        AXUIElementRef app = AXUIElementCreateApplication(pid);
        AXObserverRef ear = NULL;
        if (AXObserverCreateWithInfoCallback(pid, heard, &ear) != kAXErrorSuccess) return 4;
        CFRunLoopAddSource(CFRunLoopGetCurrent(), AXObserverGetRunLoopSource(ear), kCFRunLoopDefaultMode);
        AXError got = AXObserverAddNotification(ear, app, (__bridge CFStringRef)NSAccessibilityAnnouncementRequestedNotification, NULL);
        printf("listening\t%d\n", got);
        fflush(stdout);
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, atof(words[2]), false);
        // Vein's own icon in the menu bar, which is not part of the menus.
        CFTypeRef extras = NULL, icons = NULL;
        if (AXUIElementCopyAttributeValue(app, CFSTR("AXExtrasMenuBar"), &extras) == kAXErrorSuccess && extras)
            AXUIElementCopyAttributeValue((AXUIElementRef)extras, kAXChildrenAttribute, &icons);
        // An app that ended has none either, and that is no answer.
        if (kill(pid, 0) != 0) { fprintf(stderr, "The app has ended\n"); return 1; }
        printf("icons\t%ld\n", icons ? CFArrayGetCount(icons) : 0L);
        if (icons) CFRelease(icons);
        if (extras) CFRelease(extras);
        // Only the windows: the menu bar belongs to the system and names what the user opened lately.
        CFTypeRef windows = NULL;
        AXUIElementCopyAttributeValue(app, kAXWindowsAttribute, &windows);
        for (id window in (__bridge NSArray *)windows) walk((__bridge AXUIElementRef)window, 0);
        if (windows) CFRelease(windows);
        CFRelease(ear);
        CFRelease(app);
    }
    return 0;
}
