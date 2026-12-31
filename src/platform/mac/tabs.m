// The addresses of the tabs in a browser that runs, asked for with Apple events. Only windows that say they are ordinary ones are asked for their tabs.
#import "vein_mac.h"
#import <CoreServices/CoreServices.h>
#include <stdatomic.h>

enum { TABS_MAX = 200, WINDOWS_MAX = 100, ADDRESS_MAX = 8000 };
// Seconds for all together, and 60ths of a second for one question. Two questions can still come after the first limit, so ten seconds are never passed.
static const double ALL_PATIENCE = 7;
static const long ONE_PATIENCE = 90;

// The words of the scripting dictionary that Chrome and its relatives share.
static const OSType WINDOW = 'cwin', IDENTITY = 'ID  ', TAB = 'CrTb', ADDRESS = 'URL ', MODE = 'mode';

// Safari is missing on purpose: it lists the tabs of private windows as well, and nothing in its answers tells them apart.
static BOOL known_browser(NSString *bundle) {
    // A web page that was installed as an app has the name of its browser as a beginning.
    if (bundle.length == 0 || [bundle containsString:@".app."]) return NO;
    for (NSString *one in @[@"com.google.Chrome", @"org.chromium.Chromium", @"com.microsoft.edgemac", @"com.brave.Browser", @"com.vivaldi.Vivaldi", @"com.operasoftware.Opera",
        @"com.operasoftware.OperaGX", @"company.thebrowser.Browser"])
        if ([bundle isEqualToString:one] || [bundle hasPrefix:[one stringByAppendingString:@"."]]) return YES;
    return NO;
}

static NSAppleEventDescriptor *specifier(OSType want, NSAppleEventDescriptor *from, OSType form, NSAppleEventDescriptor *which) {
    NSAppleEventDescriptor *record = [NSAppleEventDescriptor recordDescriptor];
    [record setDescriptor:[NSAppleEventDescriptor descriptorWithTypeCode:want] forKeyword:keyAEDesiredClass];
    [record setDescriptor:from ?: [NSAppleEventDescriptor nullDescriptor] forKeyword:keyAEContainer];
    [record setDescriptor:[NSAppleEventDescriptor descriptorWithEnumCode:form] forKeyword:keyAEKeyForm];
    [record setDescriptor:which forKeyword:keyAEKeyData];
    return [record coerceToDescriptorType:typeObjectSpecifier];
}

static NSAppleEventDescriptor *every(OSType want, NSAppleEventDescriptor *from) {
    OSType all = kAEAll;
    return specifier(want, from, formAbsolutePosition, [NSAppleEventDescriptor descriptorWithDescriptorType:typeAbsoluteOrdinal bytes:&all length:sizeof all]);
}

static NSAppleEventDescriptor *part(OSType property, NSAppleEventDescriptor *from) {
    return specifier(typeProperty, from, formPropertyID, [NSAppleEventDescriptor descriptorWithTypeCode:property]);
}

// The answer to one question, or nil. `refused` is set when the user does not allow it.
static NSAppleEventDescriptor *asked(pid_t pid, NSAppleEventDescriptor *what, BOOL *refused) {
    NSAppleEventDescriptor *event = [NSAppleEventDescriptor appleEventWithEventClass:kAECoreSuite eventID:kAEGetData
        targetDescriptor:[NSAppleEventDescriptor descriptorWithProcessIdentifier:pid] returnID:kAutoGenerateReturnID transactionID:kAnyTransactionID];
    if (!what || !event) return nil;
    [event setParamDescriptor:what forKeyword:keyDirectObject];
    AppleEvent reply = { typeNull, NULL };
    OSStatus said = AESendMessage(event.aeDesc, &reply, kAEWaitReply | kAENeverInteract | kAEDoNotPromptForUserConsent, ONE_PATIENCE);
    if (said == errAEEventNotPermitted || said == errAEEventWouldRequireUserConsent) *refused = YES;
    if (said != noErr) return nil;
    NSAppleEventDescriptor *answer = [[NSAppleEventDescriptor alloc] initWithAEDescNoCopy:&reply];
    if ([answer paramDescriptorForKeyword:keyErrorNumber].int32Value != 0) return nil;
    return [answer paramDescriptorForKeyword:keyDirectObject];
}

static NSArray<NSAppleEventDescriptor *> *items_of(NSAppleEventDescriptor *list, NSInteger most) {
    if (!list) return @[];
    if (list.descriptorType != typeAEList) return @[ list ];
    NSMutableArray *items = [NSMutableArray array];
    for (NSInteger i = 1; i <= list.numberOfItems && i <= most; i++) { NSAppleEventDescriptor *one = [list descriptorAtIndex:i]; if (one) [items addObject:one]; }
    return items;
}

// Pages of the web only, one line each.
static BOOL web_address(NSString *text) {
    if (text.length == 0 || text.length > ADDRESS_MAX) return NO;
    NSString *low = text.lowercaseString;
    if (![low hasPrefix:@"http://"] && ![low hasPrefix:@"https://"]) return NO;
    NSMutableCharacterSet *odd = [NSCharacterSet.controlCharacterSet mutableCopy];
    [odd formUnionWithCharacterSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    return [text rangeOfCharacterFromSet:odd].location == NSNotFound;
}

static NSString *read_tabs(pid_t pid, double until) {
    BOOL refused = NO, missed = NO;
    NSMutableArray<NSString *> *lines = [NSMutableArray arrayWithObject:@"ok"];
    NSAppleEventDescriptor *windows = asked(pid, part(IDENTITY, every(WINDOW, nil)), &refused);
    if (refused) return @"refused";
    if (!windows) return @"none";
    BOOL told = windows.descriptorType == typeAEList && windows.numberOfItems == 0;
    for (NSAppleEventDescriptor *identity in items_of(windows, WINDOWS_MAX)) {
        if (NSProcessInfo.processInfo.systemUptime > until || vein_media_stop(2)) { missed = YES; break; }
        // By its own number, so that a window that opens meanwhile does not take the place of another.
        NSAppleEventDescriptor *window = specifier(WINDOW, nil, formUniqueID, identity);
        NSString *mode = asked(pid, part(MODE, window), &refused).stringValue;
        told = told || mode.length > 0;
        if (!mode.length) missed = YES;
        if (![mode isEqualToString:@"normal"]) continue;
        NSAppleEventDescriptor *tabs = asked(pid, part(ADDRESS, every(TAB, window)), &refused);
        if (!tabs) missed = YES;
        for (NSAppleEventDescriptor *tab in items_of(tabs, 5000)) {
            NSString *address = tab.stringValue;
            if (web_address(address) && lines.count <= TABS_MAX) [lines addObject:address];
        }
        if (refused) return @"refused";
    }
    if (missed) lines[0] = @"part";
    return told ? [lines componentsJoinedByString:@"\n"] : @"none";
}

// Whether the user allows it, who is asked once by the system. That can take as long as the user likes, so it is waited for only until `until`.
static BOOL allowed(pid_t pid, double until, BOOL *gone) {
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    __block _Atomic OSStatus said = errAEEventWouldRequireUserConsent;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSAppleEventDescriptor *target = [NSAppleEventDescriptor descriptorWithProcessIdentifier:pid];
        atomic_store(&said, AEDeterminePermissionToAutomateTarget(target.aeDesc, typeWildCard, typeWildCard, true));
        dispatch_semaphore_signal(done);
    });
    while (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC)) != 0)
        if (NSProcessInfo.processInfo.systemUptime > until || vein_media_stop(2)) break;
    OSStatus answer = atomic_load(&said);
    *gone = answer == procNotFound;
    return answer == noErr;
}

static NSRunningApplication *running_at(NSString *path) {
    NSString *place = vein_app_place([NSURL fileURLWithPath:path]);
    for (NSRunningApplication *app in NSWorkspace.sharedWorkspace.runningApplications)
        if (app.bundleURL && !app.terminated && [vein_app_place(app.bundleURL) isEqualToString:place]) return app;
    return nil;
}

uint64_t vein_browser_tabs(const uint8_t *path, size_t n, uint8_t *out, uint64_t room) {
    @autoreleasepool {
        NSString *at = path && n && n < 4096 ? [[NSString alloc] initWithBytes:path length:n encoding:NSUTF8StringEncoding] : nil;
        NSString *answer = @"none";
        NSRunningApplication *app = at.isAbsolutePath ? running_at(at) : nil;
        double until = NSProcessInfo.processInfo.systemUptime + ALL_PATIENCE;
        if (app && known_browser(app.bundleIdentifier)) {
            BOOL gone = NO;
            answer = allowed(app.processIdentifier, until, &gone) ? read_tabs(app.processIdentifier, until) : gone ? @"none" : @"refused";
        }
        NSData *all = [answer dataUsingEncoding:NSUTF8StringEncoding];
        if (out && room >= all.length) memcpy(out, all.bytes, all.length);
        return all.length;
    }
}
