// System controls (`SYS-01`..`SYS-26`) on macOS using public frameworks & tools (zero shells). They run on a worker, so each waits for what it started
// and answers what became of it. Sending Apple events needs the entitlement in scripts/vein.entitlements.
#import "vein_mac.h"
#import <CoreServices/CoreServices.h>

enum {
    SYS_SHUTDOWN = 1, SYS_RESTART = 2, SYS_SLEEP = 3, SYS_LOGOUT = 4, SYS_LOCK = 5, SYS_DARK_MODE = 6,
    SYS_DISPLAY_OFF = 7, SYS_STAGE_MANAGER = 8, SYS_MEDIA_PLAY = 9, SYS_MEDIA_NEXT = 10, SYS_MEDIA_PREV = 11,
    SYS_VOL_UP = 12, SYS_VOL_DOWN = 13, SYS_VOL_MUTE = 14, SYS_MIC_MUTE = 15, SYS_WIFI_TOGGLE = 16,
    SYS_EMPTY_TRASH = 17, SYS_EJECT_DISKS = 18, SYS_SHOW_DESKTOP = 19, SYS_DARK_ON = 20, SYS_DARK_OFF = 21,
    SYS_HIDDEN_FILES = 22, SYS_QUIT_FRONT = 23, SYS_QUIT_ALL = 24, SYS_RESTART_FRONT = 25,
    SYS_HIDE_FRONT = 26, SYS_HIDE_OTHERS = 27, SYS_SHOW_ALL = 28
};

// The user did not allow Vein what this needs: to control another app, or Accessibility. What is asked for can also be impossible now: there is nothing to
// take out, it is still in use, or an app stays open because it asks something.
enum { NOT_ALLOWED = 3, NO_ACCESS = 4, NOTHING_THERE = 5, IN_USE = 6, STAYS_OPEN = 7 };

// Whether the user, once asked by the system, did not allow Vein to control this app. It asks only once.
static BOOL refused(const char *bundle) {
    AEAddressDesc target;
    if (AECreateDesc(typeApplicationBundleID, bundle, (Size)strlen(bundle), &target) != noErr) return NO;
    OSStatus may = AEDeterminePermissionToAutomateTarget(&target, typeWildCard, typeWildCard, false);
    AEDisposeDesc(&target);
    return may == errAEEventNotPermitted || may == errAEEventWouldRequireUserConsent;
}

static int32_t send_loginwindow_event(AEEventID eventID) {
    const char *bundle = "com.apple.loginwindow";
    AEAddressDesc target;
    if (AECreateDesc(typeApplicationBundleID, bundle, strlen(bundle), &target) != noErr) return 0;
    AppleEvent ev, reply;
    OSStatus err = AECreateAppleEvent(kCoreEventClass, eventID, &target, kAutoGenerateReturnID, kAnyTransactionID, &ev);
    AEDisposeDesc(&target);
    if (err != noErr) return 0;
    err = AESendMessage(&ev, &reply, kAENoReply, kAEDefaultTimeout);
    AEDisposeDesc(&ev);
    return err == noErr ? 1 : refused(bundle) ? NOT_ALLOWED : 0;
}

// False when it did not come, or when Vein quits meanwhile.
static BOOL wait_for(dispatch_semaphore_t it, int64_t patience) {
    for (int64_t waited = 0; waited < patience; waited += 200 * NSEC_PER_MSEC) {
        if (dispatch_semaphore_wait(it, dispatch_time(DISPATCH_TIME_NOW, 200 * NSEC_PER_MSEC)) == 0) return YES;
        if (vein_media_stop(2)) return NO;
    }
    return NO;
}

// Longer than anyone needs to answer a question of the system about permission.
static const int64_t TOOL_PATIENCE = 60 * NSEC_PER_SEC;
// Finder answers only when a large Trash is really empty. Quitting Vein ends the wait at once.
static const int64_t TRASH_PATIENCE = 6 * 3600 * NSEC_PER_SEC;

// 1 only when the program ended well.
static int32_t run_tool_for(NSString *exe, NSArray<NSString *> *args, int64_t patience) {
    if (![NSFileManager.defaultManager isExecutableFileAtPath:exe]) return 0;
    NSTask *task = [NSTask new];
    task.executableURL = [NSURL fileURLWithPath:exe];
    task.arguments = args;
    task.standardOutput = [NSFileHandle fileHandleWithNullDevice];
    task.standardError = [NSFileHandle fileHandleWithNullDevice];
    dispatch_semaphore_t ended = dispatch_semaphore_create(0);
    task.terminationHandler = ^(NSTask *it) { (void)it; dispatch_semaphore_signal(ended); };
    if (![task launchAndReturnError:nil]) return 0;
    if (!wait_for(ended, patience)) { [task terminate]; return 0; }
    return task.terminationStatus == 0 ? 1 : 0;
}

static int32_t run_tool(NSString *exe, NSArray<NSString *> *args) { return run_tool_for(exe, args, TOOL_PATIENCE); }

// The same for one line of AppleScript that controls another app. The system asks the user about that once.
static int32_t run_script_for(NSString *line, const char *bundle, int64_t patience) {
    if (run_tool_for(@"/usr/bin/osascript", @[ @"-e", line ], patience)) return 1;
    return refused(bundle) ? NOT_ALLOWED : 0;
}

static int32_t run_script(NSString *line, const char *bundle) { return run_script_for(line, bundle, TOOL_PATIENCE); }

static NSString *run_tool_capture(NSString *exe, NSArray<NSString *> *args) {
    if (![NSFileManager.defaultManager isExecutableFileAtPath:exe]) return nil;
    NSTask *task = [NSTask new];
    task.executableURL = [NSURL fileURLWithPath:exe];
    task.arguments = args;
    NSPipe *pipe = [NSPipe pipe];
    task.standardOutput = pipe;
    task.standardError = [NSFileHandle fileHandleWithNullDevice];
    NSError *err = nil;
    if (![task launchAndReturnError:&err]) return nil;
    // Read first: a program with much to say would wait for a reader for ever.
    NSData *d = [pipe.fileHandleForReading readDataToEndOfFile];
    [task waitUntilExit];
    return d ? [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding] : nil;
}

static int32_t post_media_key(int32_t key_code) {
    // Without the permission the system drops the keys and says nothing.
    if (!AXIsProcessTrusted()) return NO_ACCESS;
    for (int down = 1; down >= 0; down--) {
        NSInteger d1 = ((NSInteger)key_code << 16) | ((down ? 0xa : 0xb) << 8);
        NSEvent *ev = [NSEvent otherEventWithType:NSEventTypeSystemDefined location:NSZeroPoint
            modifierFlags:(down ? 0xa00 : 0xb00) timestamp:0 windowNumber:0 context:nil subtype:8 data1:d1 data2:-1];
        if (!ev || !ev.CGEvent) return 0;
        CGEventPost(kCGHIDEventTap, ev.CGEvent);
    }
    return 1;
}

static int32_t toggle_wifi_mac(void) {
    NSString *ports = run_tool_capture(@"/usr/sbin/networksetup", @[ @"-listallhardwareports" ]);
    NSString *dev = @"en0";
    if (ports) {
        NSArray<NSString *> *lines = [ports componentsSeparatedByString:@"\n"];
        BOOL seenWifi = NO;
        for (NSString *l in lines) {
            if ([l containsString:@"Wi-Fi"] || [l containsString:@"AirPort"]) seenWifi = YES;
            else if (seenWifi && [l hasPrefix:@"Device: "]) { dev = [[l substringFromIndex:8] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]; break; }
        }
    }
    NSString *st = run_tool_capture(@"/usr/sbin/networksetup", @[ @"-getairportpower", dev ]);
    if (!st) return 0;
    BOOL isOn = [st rangeOfString:@": On" options:NSCaseInsensitiveSearch].location != NSNotFound;
    return run_tool(@"/usr/sbin/networksetup", @[ @"-setairportpower", dev, isOn ? @"off" : @"on" ]);
}

static int32_t eject_removable_disks_mac(void) {
    NSArray<NSURL *> *vols = [NSFileManager.defaultManager mountedVolumeURLsIncludingResourceValuesForKeys:
        @[ NSURLVolumeIsRemovableKey, NSURLVolumeIsEjectableKey, NSURLVolumeIsInternalKey ]
        options:NSVolumeEnumerationSkipHiddenVolumes];
    NSMutableArray<NSURL *> *asked = [NSMutableArray array];
    for (NSURL *u in vols) {
        NSNumber *rem = nil, *ej = nil, *intl = nil;
        [u getResourceValue:&rem forKey:NSURLVolumeIsRemovableKey error:nil];
        [u getResourceValue:&ej forKey:NSURLVolumeIsEjectableKey error:nil];
        [u getResourceValue:&intl forKey:NSURLVolumeIsInternalKey error:nil];
        if ((rem.boolValue || ej.boolValue) && !intl.boolValue) [asked addObject:u];
    }
    if (asked.count == 0) return NOTHING_THERE;
    // A stick with two parts goes with the first of them, and the second then says that it failed. So what counts is what is still there at the end.
    for (NSURL *u in asked) [NSWorkspace.sharedWorkspace unmountAndEjectDeviceAtURL:u error:nil];
    NSArray<NSURL *> *left = [NSFileManager.defaultManager mountedVolumeURLsIncludingResourceValuesForKeys:nil options:0];
    for (NSURL *u in asked) if ([left containsObject:u]) return IN_USE;
    return 1;
}

// Presses the system's own lock keys, Control-Command-Q, which needs the Accessibility permission. Without it the display is
// put to sleep and 2 comes back, because that locks only when the Mac asks for the password straight away.
static int32_t lock_screen(void) {
    if (!AXIsProcessTrusted()) return run_tool(@"/usr/bin/pmset", @[ @"displaysleepnow" ]) ? 2 : 0;
    int q = vein_key_for('q');
    CGEventSourceRef source = CGEventSourceCreate(kCGEventSourceStateHIDSystemState);
    for (int down = 1; down >= 0; down--) {
        CGEventRef key = CGEventCreateKeyboardEvent(source, (CGKeyCode)q, down);
        if (!key) { if (source) CFRelease(source); return 0; }
        CGEventSetFlags(key, kCGEventFlagMaskCommand | kCGEventFlagMaskControl);
        CGEventPost(kCGHIDEventTap, key);
        CFRelease(key);
    }
    if (source) CFRelease(source);
    return 1;
}

int32_t vein_system_action(uint32_t action) {
    @autoreleasepool {
        pid_t me = getpid();
        switch (action) {
            case SYS_SHUTDOWN: return send_loginwindow_event(kAEShutDown);
            case SYS_RESTART: return send_loginwindow_event(kAERestart);
            case SYS_SLEEP: return send_loginwindow_event(kAESleep);
            case SYS_LOGOUT: return send_loginwindow_event(kAEReallyLogOut);
            case SYS_LOCK: return lock_screen();
            case SYS_DARK_MODE:
                return run_script(@"tell application \"System Events\" to tell appearance preferences to set dark mode to not dark mode", "com.apple.systemevents");
            case SYS_DARK_ON:
                return run_script(@"tell application \"System Events\" to tell appearance preferences to set dark mode to true", "com.apple.systemevents");
            case SYS_DARK_OFF:
                return run_script(@"tell application \"System Events\" to tell appearance preferences to set dark mode to false", "com.apple.systemevents");
            case SYS_DISPLAY_OFF: return run_tool(@"/usr/bin/pmset", @[ @"displaysleepnow" ]);
            case SYS_STAGE_MANAGER: {
                CFStringRef dom = CFSTR("com.apple.WindowManager"), key = CFSTR("GloballyEnabled");
                Boolean ok = false;
                Boolean cur = CFPreferencesGetAppBooleanValue(key, dom, &ok);
                CFPreferencesSetAppValue(key, (ok && cur) ? kCFBooleanFalse : kCFBooleanTrue, dom);
                CFPreferencesAppSynchronize(dom);
                return run_tool(@"/usr/bin/killall", @[ @"Dock" ]);
            }
            case SYS_MEDIA_PLAY: return post_media_key(16);
            case SYS_MEDIA_NEXT: return post_media_key(17);
            case SYS_MEDIA_PREV: return post_media_key(18);
            case SYS_VOL_UP: return run_tool(@"/usr/bin/osascript", @[ @"-e", @"set volume output volume (output volume of (get volume settings) + 10)" ]);
            case SYS_VOL_DOWN: return run_tool(@"/usr/bin/osascript", @[ @"-e", @"set volume output volume (output volume of (get volume settings) - 10)" ]);
            case SYS_VOL_MUTE: return run_tool(@"/usr/bin/osascript", @[ @"-e", @"set volume output muted (not (output muted of (get volume settings)))" ]);
            case SYS_MIC_MUTE: return run_tool(@"/usr/bin/osascript", @[ @"-e", @"if input volume of (get volume settings) > 0 then set volume input volume 0 else set volume input volume 80" ]);
            case SYS_WIFI_TOGGLE: return toggle_wifi_mac();
            case SYS_EMPTY_TRASH: {
                // By itself AppleScript waits two minutes for an answer, and Finder gives it when the Trash is empty.
                NSString *line = [NSString stringWithFormat:@"with timeout of %lld seconds\ntell application \"Finder\" to empty trash\nend timeout", TRASH_PATIENCE / NSEC_PER_SEC];
                return run_script_for(line, "com.apple.finder", TRASH_PATIENCE);
            }
            case SYS_EJECT_DISKS: return eject_removable_disks_mac();
            case SYS_SHOW_DESKTOP: {
                for (NSRunningApplication *a in NSWorkspace.sharedWorkspace.runningApplications) {
                    if (a.activationPolicy == NSApplicationActivationPolicyRegular && a.processIdentifier != me) [a hide];
                }
                return 1;
            }
            case SYS_HIDDEN_FILES: {
                CFStringRef dom = CFSTR("com.apple.finder"), key = CFSTR("AppleShowAllFiles");
                Boolean ok = false;
                Boolean cur = CFPreferencesGetAppBooleanValue(key, dom, &ok);
                CFPreferencesSetAppValue(key, (ok && cur) ? kCFBooleanFalse : kCFBooleanTrue, dom);
                CFPreferencesAppSynchronize(dom);
                return run_tool(@"/usr/bin/killall", @[ @"Finder" ]);
            }
            case SYS_QUIT_FRONT: {
                NSRunningApplication *a = NSWorkspace.sharedWorkspace.frontmostApplication;
                if (!a || a.processIdentifier == me || [a.bundleIdentifier isEqualToString:@"com.apple.finder"]) return 0;
                return [a terminate] ? 1 : 0;
            }
            case SYS_QUIT_ALL: {
                for (NSRunningApplication *a in NSWorkspace.sharedWorkspace.runningApplications) {
                    if (a.activationPolicy != NSApplicationActivationPolicyRegular || a.processIdentifier == me) continue;
                    if ([a.bundleIdentifier isEqualToString:@"com.apple.finder"]) continue;
                    [a terminate];
                }
                return 1;
            }
            case SYS_RESTART_FRONT: {
                NSRunningApplication *a = NSWorkspace.sharedWorkspace.frontmostApplication;
                if (!a || a.processIdentifier == me || !a.bundleURL) return 0;
                NSURL *url = a.bundleURL;
                if (![a terminate]) return 0;
                // It may ask about unsaved work. Opened too early, the system would only bring the old one to the front.
                for (int waited = 0; !a.terminated && waited < 200 && !vein_media_stop(2); waited++) usleep(100000);
                if (!a.terminated) return STAYS_OPEN;
                dispatch_semaphore_t opened = dispatch_semaphore_create(0);
                __block BOOL ok = NO;
                [NSWorkspace.sharedWorkspace openApplicationAtURL:url configuration:[NSWorkspaceOpenConfiguration configuration]
                    completionHandler:^(NSRunningApplication *app, NSError *error) { ok = app != nil && error == nil; dispatch_semaphore_signal(opened); }];
                return wait_for(opened, 20 * NSEC_PER_SEC) && ok ? 1 : 0;
            }
            case SYS_HIDE_FRONT: {
                NSRunningApplication *a = NSWorkspace.sharedWorkspace.frontmostApplication;
                if (!a || a.processIdentifier == me) return 0;
                return [a hide] ? 1 : 0;
            }
            case SYS_HIDE_OTHERS: {
                NSRunningApplication *front = NSWorkspace.sharedWorkspace.frontmostApplication;
                for (NSRunningApplication *a in NSWorkspace.sharedWorkspace.runningApplications) {
                    if (a.activationPolicy != NSApplicationActivationPolicyRegular || a.processIdentifier == me) continue;
                    if (front && a.processIdentifier == front.processIdentifier) continue;
                    [a hide];
                }
                return 1;
            }
            case SYS_SHOW_ALL: {
                for (NSRunningApplication *a in NSWorkspace.sharedWorkspace.runningApplications) {
                    if (a.activationPolicy == NSApplicationActivationPolicyRegular && a.hidden) [a unhide];
                }
                return 1;
            }
            default: return 0;
        }
    }
}

int32_t vein_quit_app(const uint8_t *name, uint64_t len) {
    @autoreleasepool {
        if (!name || len == 0 || len > 128) return 0;
        NSString *want = [[[NSString alloc] initWithBytes:name length:(NSUInteger)len encoding:NSUTF8StringEncoding] lowercaseString];
        if (want.length == 0) return 0;
        pid_t me = getpid();
        for (NSRunningApplication *a in NSWorkspace.sharedWorkspace.runningApplications) {
            if (a.activationPolicy != NSApplicationActivationPolicyRegular || a.processIdentifier == me) continue;
            if ([a.bundleIdentifier isEqualToString:@"com.apple.finder"]) continue;
            NSString *n = [a.localizedName ?: @"" lowercaseString];
            NSString *b = [a.bundleIdentifier ?: @"" lowercaseString];
            if ([n isEqualToString:want] || [b isEqualToString:want]) return [a terminate] ? 1 : 0;
        }
        return 0;
    }
}
