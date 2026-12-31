// Facts about apps, what runs, what starts at login, ending a program, and the Trash. Public interfaces only.
#import "vein_mac.h"
#import <CoreServices/CoreServices.h>
#import <Security/Security.h>
#include <fcntl.h>
#include <libproc.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

enum { PATH_BYTES = 4096, FILES_MAX = 2000, PLIST_MAX = 4 * 1024 * 1024 };

static NSString *given(const uint8_t *bytes, uint64_t len) { return bytes && len > 0 && len < PATH_BYTES ? [[NSString alloc] initWithBytes:bytes length:(NSUInteger)len encoding:NSUTF8StringEncoding] : nil; }

// Values come from other people's files. A tab or line break would end one too early.
static NSString *plain(id value) {
    if (![value isKindOfClass:NSString.class]) return @"";
    NSString *text = [[value componentsSeparatedByCharactersInSet:NSCharacterSet.controlCharacterSet] componentsJoinedByString:@" "];
    return text.length > 1000 ? [text substringToIndex:[text rangeOfComposedCharacterSequenceAtIndex:1000].location] : text;
}

static uint64_t answer(NSString *text, uint8_t *out, uint64_t cap) {
    NSData *bytes = [text dataUsingEncoding:NSUTF8StringEncoding allowLossyConversion:YES];
    if (out && bytes.length <= cap) memcpy(out, bytes.bytes, bytes.length);
    return bytes.length;
}

static NSDictionary *read_plist(NSString *path) {
    // Another program chose what is at this path. Opening a pipe would wait for ever, so only an ordinary file is read.
    int fd = open(path.fileSystemRepresentation, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return nil;
    struct stat now;
    NSMutableData *data = nil;
    if (fstat(fd, &now) == 0 && S_ISREG(now.st_mode) && now.st_size > 0 && now.st_size <= PLIST_MAX) {
        data = [NSMutableData dataWithLength:(NSUInteger)now.st_size];
        ssize_t got = read(fd, data.mutableBytes, data.length);
        data.length = got > 0 ? (NSUInteger)got : 0;
    }
    close(fd);
    id found = data.length > 0 ? [NSPropertyListSerialization propertyListWithData:data options:0 format:NULL error:nil] : nil;
    return [found isKindOfClass:NSDictionary.class] ? found : nil;
}

// What an app has to be signed for before it may do it.
static NSDictionary *signed_rights(NSURL *url) {
    SecStaticCodeRef code = NULL;
    if (SecStaticCodeCreateWithPath((__bridge CFURLRef)url, kSecCSDefaultFlags, &code) != errSecSuccess || !code) return nil;
    CFDictionaryRef info = NULL;
    OSStatus got = SecCodeCopySigningInformation(code, kSecCSRequirementInformation, &info);
    CFRelease(code);
    NSDictionary *all = CFBridgingRelease(info);
    id rights = got == errSecSuccess ? all[(__bridge id)kSecCodeInfoEntitlementsDict] : nil;
    return [rights isKindOfClass:NSDictionary.class] ? rights : nil;
}

// Lines of a kind and a value: id, version, build, used (seconds), feed, store, ask (the key of something the app may ask for), right.
uint64_t vein_app_facts(const uint8_t *path, uint64_t path_len, uint32_t deep, uint8_t *out, uint64_t cap) {
    @autoreleasepool {
        NSString *bundle = given(path, path_len);
        if (!bundle) return 0;
        NSString *inside = [bundle stringByAppendingPathComponent:@"Contents"];
        NSDictionary *info = read_plist([inside stringByAppendingPathComponent:@"Info.plist"]);
        // Apps made for iPad have another shape, with the real one inside.
        if (!info) info = read_plist([bundle stringByAppendingPathComponent:@"WrappedBundle/Info.plist"]);
        if (!info) return 0;
        NSMutableString *text = [NSMutableString string];
        [text appendFormat:@"id\t%@\n", plain(info[@"CFBundleIdentifier"])];
        [text appendFormat:@"version\t%@\n", plain(info[@"CFBundleShortVersionString"])];
        [text appendFormat:@"build\t%@\n", plain(info[@"CFBundleVersion"])];
        [text appendFormat:@"feed\t%@\n", plain(info[@"SUFeedURL"])];
        if ([NSFileManager.defaultManager fileExistsAtPath:[inside stringByAppendingPathComponent:@"_MASReceipt/receipt"]]) [text appendString:@"store\t1\n"];
        MDItemRef item = MDItemCreate(NULL, (__bridge CFStringRef)bundle);
        if (item) {
            id used = CFBridgingRelease(MDItemCopyAttribute(item, kMDItemLastUsedDate));
            if ([used isKindOfClass:NSDate.class] && [used timeIntervalSince1970] > 0) [text appendFormat:@"used\t%.0f\n", [used timeIntervalSince1970]];
            CFRelease(item);
        }
        if (deep) {
            for (NSString *key in [info.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
                if ([key isKindOfClass:NSString.class] && [key hasPrefix:@"NS"] && [key hasSuffix:@"UsageDescription"]) [text appendFormat:@"ask\t%@\n", plain(key)];
            }
            NSDictionary *rights = signed_rights([NSURL fileURLWithPath:bundle]);
            for (NSString *key in [rights.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
                id value = rights[key];
                if ([value isKindOfClass:NSNumber.class] ? [value boolValue] : [value isKindOfClass:NSArray.class] && [value count] > 0) [text appendFormat:@"right\t%@\n", plain(key)];
            }
        }
        return answer(text, out, cap);
    }
}

// Whether the system knows an app with this identifier, wherever it is, other than the one at `except`: 1 yes, 0 no.
int32_t vein_app_known(const uint8_t *id, uint64_t id_len, const uint8_t *except, uint64_t except_len) {
    @autoreleasepool {
        NSString *name = given(id, id_len);
        if (!name) return 1;
        NSString *own = given(except, except_len);
        NSURL *mine = own ? [NSURL fileURLWithPath:own].URLByResolvingSymlinksInPath : nil;
        for (NSURL *url in [NSWorkspace.sharedWorkspace URLsForApplicationsWithBundleIdentifier:name]) {
            // One in the Trash is on its way out.
            if ([url.path rangeOfString:@"/.Trash"].location != NSNotFound || [url.URLByResolvingSymlinksInPath isEqual:mine]) continue;
            return 1;
        }
        return 0;
    }
}

// Apps that run: `number\tkind\tpath\tname`. Kind 0 has a place in the Dock, 1 only a menu or window now and then, 2 is never seen.
uint64_t vein_running_apps(uint8_t *out, uint64_t cap) {
    @autoreleasepool {
        NSMutableString *text = [NSMutableString string];
        for (NSRunningApplication *app in NSWorkspace.sharedWorkspace.runningApplications) {
            NSString *path = app.bundleURL.path;
            if (path.length == 0 || app.processIdentifier <= 0 || app.terminated || [path rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location != NSNotFound) continue;
            int kind = app.activationPolicy == NSApplicationActivationPolicyRegular ? 0 : app.activationPolicy == NSApplicationActivationPolicyAccessory ? 1 : 2;
            [text appendFormat:@"%d\t%d\t%@\t%@\n", app.processIdentifier, kind, path, plain(app.localizedName ?: @"")];
        }
        return answer(text, out, cap);
    }
}

static void add_jobs(NSString *folder, int who, NSMutableString *text) {
    NSArray<NSString *> *names = [[NSFileManager.defaultManager contentsOfDirectoryAtPath:folder error:nil] sortedArrayUsingSelector:@selector(compare:)];
    NSUInteger count = 0;
    for (NSString *name in names) {
        if (![name hasSuffix:@".plist"] || count++ >= FILES_MAX) continue;
        NSString *path = [folder stringByAppendingPathComponent:name];
        NSDictionary *job = read_plist(path);
        if (!job || [path rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location != NSNotFound) continue;
        NSArray *words = [job[@"ProgramArguments"] isKindOfClass:NSArray.class] ? job[@"ProgramArguments"] : @[];
        NSString *program = plain(job[@"Program"]);
        if (program.length == 0) program = plain(words.firstObject);
        // Others only wait until something needs them.
        id keep = job[@"KeepAlive"];
        BOOL starts = ([job[@"RunAtLoad"] isKindOfClass:NSNumber.class] && [job[@"RunAtLoad"] boolValue]) || ([keep isKindOfClass:NSNumber.class] && [keep boolValue]);
        BOOL off = [job[@"Disabled"] isKindOfClass:NSNumber.class] && [job[@"Disabled"] boolValue];
        [text appendFormat:@"%d\t%d\t%@\t%@\t%@\n", who, off ? 2 : starts ? 1 : 0, plain(job[@"Label"]), program, path];
    }
}

// What starts by itself: `who\twhen\tname\tprogram\tfile`. Who: 0 for this user, 1 for every user, 2 as the system.
// When: 1 at login or start, 0 when needed, 2 switched off in its file.
uint64_t vein_login_programs(const uint8_t *home, uint64_t home_len, uint8_t *out, uint64_t cap) {
    @autoreleasepool {
        NSMutableString *text = [NSMutableString string];
        NSString *own = given(home, home_len);
        if (own) add_jobs([own stringByAppendingPathComponent:@"Library/LaunchAgents"], 0, text);
        add_jobs(@"/Library/LaunchAgents", 1, text);
        add_jobs(@"/Library/LaunchDaemons", 2, text);
        return answer(text, out, cap);
    }
}

// Ends process `number`, but only while it is still the program at `path`: 1 asked or done, 0 it is gone, -1 refused, -2 not possible here.
int32_t vein_end_process(uint32_t number, const uint8_t *path, uint64_t path_len, uint32_t force) {
    @autoreleasepool {
        NSString *wanted = given(path, path_len);
        pid_t pid = (pid_t)number;
        if (!wanted || pid <= 1 || pid == getpid()) return -1;
        char now[PROC_PIDPATHINFO_MAXSIZE] = "";
        if (proc_pidpath(pid, now, sizeof now) <= 0) return kill(pid, 0) == 0 || errno == EPERM ? -1 : 0;
        // Byte for byte as the system gave it. Another form of the same accent would look like another program.
        if (strlen(now) != path_len || memcmp(now, path, (size_t)path_len) != 0) return 0;
        // An app is asked the way its own menu does, so that it can ask about unsaved work.
        NSRunningApplication *app = force ? nil : [NSRunningApplication runningApplicationWithProcessIdentifier:pid];
        if (app) return [app terminate] ? 1 : app.terminated ? 0 : -1;
        if (kill(pid, force ? SIGKILL : SIGTERM) == 0) return 1;
        return errno == ESRCH ? 0 : -1;
    }
}

// Moves something to the Trash. The answer begins with 1 done, 0 not there, -1 refused, -2 not possible here, then a tab and its place there.
uint64_t vein_trash(const uint8_t *path, uint64_t path_len, uint8_t *out, uint64_t cap) {
    @autoreleasepool {
        NSString *from = given(path, path_len);
        NSFileManager *files = NSFileManager.defaultManager;
        // Looks at a link itself, not at what it leads to.
        if (!from || ![files attributesOfItemAtPath:from error:nil]) return answer(@"0\t", out, cap);
        NSURL *to = nil;
        if (![files trashItemAtURL:[NSURL fileURLWithPath:from] resultingItemURL:&to error:nil]) return answer(@"-1\t", out, cap);
        return answer([NSString stringWithFormat:@"1\t%@", to.path ?: @""], out, cap);
    }
}

// Every app has a folder of its own here.
uint64_t vein_store_apps(uint8_t *out, uint64_t cap) { (void)out; (void)cap; return 0; }
