// Watching the clipboard, reading it once per change, and putting things back.
#import "vein_mac.h"
#import <ImageIO/ImageIO.h>
#include <os/lock.h>
#include <stdatomic.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

static const NSUInteger kTextMax = 500 * 1024;
static const NSUInteger kImageMax = 40 * 1024 * 1024;
static const uint64_t kSwitchGraceNs = 750ULL * NSEC_PER_MSEC;

// What was taken last, waiting for Blood to fetch it. Main thread only.
static NSData *g_text, *g_app, *g_app_id, *g_prev_app_id;

// One copy, with the app that was in front when it was seen.
@interface VeinCopied : NSObject
@property NSInteger change;
@property uint32_t kind;
@property NSData *body, *app, *appId, *prevId;
@end
@implementation VeinCopied
@end
static NSMutableArray<VeinCopied *> *g_copies;
static os_unfair_lock g_copies_lock = OS_UNFAIR_LOCK_INIT;
// Bounded FIFO of images read on the main thread and saved on the worker thread.
static NSMutableArray<NSData *> *g_images;
static os_unfair_lock g_image_lock = OS_UNFAIR_LOCK_INIT;

// Tracks active/previous frontmost app so Cmd-C -> Cmd-Tab from an ignored app cannot race the poll.
static os_unfair_lock g_app_lock = OS_UNFAIR_LOCK_INIT;
static NSString *g_active_name, *g_active_id, *g_last_left_id;
static uint64_t g_last_switch_ns;
static id g_app_observer;

static uint64_t uptime_ns(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }

static void record_frontmost_locked(NSRunningApplication *app, BOOL switched) {
    NSString *bid = app.bundleIdentifier ?: @"";
    NSString *name = app.localizedName ?: @"";
    if (switched && g_active_id.length > 0 && ![g_active_id isEqualToString:bid]) {
        g_last_left_id = g_active_id;
        g_last_switch_ns = uptime_ns();
    }
    g_active_name = name;
    g_active_id = bid;
}

// Every picture here has a job waiting for it, so a full list refuses the new one instead of dropping an old one.
static BOOL hold_image(NSData *data) {
    os_unfair_lock_lock(&g_image_lock);
    if (!g_images) g_images = [NSMutableArray array];
    BOOL room = g_images.count < 4;
    if (room) [g_images addObject:data];
    os_unfair_lock_unlock(&g_image_lock);
    return room;
}

static void drop_newest_image(void) {
    os_unfair_lock_lock(&g_image_lock);
    [g_images removeLastObject];
    os_unfair_lock_unlock(&g_image_lock);
}

static NSData *take_image(void) {
    os_unfair_lock_lock(&g_image_lock);
    NSData *data = g_images.firstObject;
    if (data) [g_images removeObjectAtIndex:0];
    os_unfair_lock_unlock(&g_image_lock);
    return data;
}

static dispatch_source_t g_timer;
static NSInteger g_own = -1;

// Tests use a clipboard of their own (`VEIN_PASTEBOARD=vein.test*`). Any other name means one fixed board: neither the user's nor somebody else's.
NSPasteboard *vein_board(void) {
    const char *name = getenv("VEIN_PASTEBOARD");
    if (name && *name) return [NSPasteboard pasteboardWithName:strncmp(name, "vein.test", 9) == 0 ? @(name) : @"vein.test.other"];
    return NSPasteboard.generalPasteboard;
}

static void read_soon(VeinCopied *copy, dispatch_source_t timer, int tries);

// A copy that is not kept: marked as private, too large, or of an unknown kind. It is told without anything of it, because the one before is not what was copied last
// any more.
enum { COPY_UNKEPT = 4 };

// Which app is in front now, and which was until a moment ago.
static VeinCopied *noted_copy(NSInteger change) {
    VeinCopied *copy = [VeinCopied new];
    copy.change = change;
    NSRunningApplication *app = NSWorkspace.sharedWorkspace.frontmostApplication;
    NSString *prev = @"";
    os_unfair_lock_lock(&g_app_lock);
    record_frontmost_locked(app, YES);
    if (g_last_left_id.length > 0 && uptime_ns() - g_last_switch_ns <= kSwitchGraceNs) prev = g_last_left_id;
    os_unfair_lock_unlock(&g_app_lock);
    copy.app = [(app.localizedName ?: @"") dataUsingEncoding:NSUTF8StringEncoding];
    copy.appId = [(app.bundleIdentifier ?: @"") dataUsingEncoding:NSUTF8StringEncoding];
    copy.prevId = [prev dataUsingEncoding:NSUTF8StringEncoding];
    return copy;
}

// macOS does not announce copies, so the change counter is checked every 200 ms off the main thread. Only the main thread reads: the system's object is one
// for the whole program, and two threads that read it after the same copy end the program.
// App switches are observed directly so Cmd-C -> Cmd-Tab from an ignored app stays attributed safely.
void vein_clip_watch(uint32_t on) {
    if (g_timer) { dispatch_source_cancel(g_timer); g_timer = nil; }
    os_unfair_lock_lock(&g_copies_lock);
    [g_copies removeAllObjects];
    os_unfair_lock_unlock(&g_copies_lock);
    if (!on) {
        if (g_app_observer) {
            [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:g_app_observer];
            g_app_observer = nil;
        }
        return;
    }
    os_unfair_lock_lock(&g_app_lock);
    record_frontmost_locked(NSWorkspace.sharedWorkspace.frontmostApplication, NO);
    os_unfair_lock_unlock(&g_app_lock);
    if (!g_app_observer) {
        g_app_observer = [NSWorkspace.sharedWorkspace.notificationCenter
            addObserverForName:NSWorkspaceDidActivateApplicationNotification
            object:nil queue:nil usingBlock:^(NSNotification *note) {
                NSRunningApplication *app = note.userInfo[NSWorkspaceApplicationKey];
                if (!app) return;
                os_unfair_lock_lock(&g_app_lock);
                record_frontmost_locked(app, YES);
                os_unfair_lock_unlock(&g_app_lock);
            }];
    }
    NSPasteboard *watched = vein_board();
    g_timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_global_queue(QOS_CLASS_UTILITY, 0));
    dispatch_source_set_timer(g_timer, dispatch_time(DISPATCH_TIME_NOW, 0), 200 * NSEC_PER_MSEC, 50 * NSEC_PER_MSEC);
    __block NSInteger last = watched.changeCount;
    dispatch_source_t timer = g_timer;
    __weak dispatch_source_t own = timer;
    dispatch_source_set_event_handler(timer, ^{
        @autoreleasepool {
            NSInteger now = watched.changeCount;
            if (now == last) return;
            last = now;
            dispatch_source_t still = own;
            if (still) read_soon(noted_copy(now), still, 0);
        }
    });
    dispatch_resume(g_timer);
}

// 0 not known, 1 asks each time, 2 allowed, 3 refused.
uint32_t vein_clip_access(void) {
    if (@available(macOS 15.4, *)) return (uint32_t)vein_board().accessBehavior;
    return 2;
}

static BOOL is_private(NSPasteboard *b) {
    // The marks that password managers and other tools put on what must not be kept (nspasteboard.org).
    for (NSString *mark in @[ @"org.nspasteboard.ConcealedType", @"org.nspasteboard.TransientType", @"org.nspasteboard.AutoGeneratedType",
                              @"com.agilebits.onepassword", @"com.typeit4me.clipping", @"de.petermaurer.TransientPasteboardType" ])
        if ([b.types containsObject:mark]) return YES;
    return NO;
}

static NSArray<NSString *> *paths_on(NSPasteboard *b) {
    NSMutableArray *paths = [NSMutableArray array];
    for (NSURL *url in [b readObjectsForClasses:@[ NSURL.class ] options:@{ NSPasteboardURLReadingFileURLsOnlyKey : @YES }])
        if (url.path && ![url.path containsString:@"\n"]) [paths addObject:url.path];
    return paths;
}

static void read_into(VeinCopied *copy, NSPasteboard *b) {
    if ([b canReadObjectForClasses:@[ NSURL.class ] options:@{ NSPasteboardURLReadingFileURLsOnlyKey : @YES }]) {
        NSArray *paths = paths_on(b);
        copy.body = [[paths componentsJoinedByString:@"\n"] dataUsingEncoding:NSUTF8StringEncoding];
        copy.kind = paths.count > 0 ? 2 : 0;
        return;
    }
    NSString *text = [b stringForType:NSPasteboardTypeString];
    if (text.length > 0) {
        copy.body = [text dataUsingEncoding:NSUTF8StringEncoding];
        copy.kind = copy.body.length > 0 && copy.body.length <= kTextMax ? 1 : 0;
    } else {
        copy.body = [b dataForType:NSPasteboardTypePNG] ?: [b dataForType:NSPasteboardTypeTIFF];
        copy.kind = copy.body.length > 0 && copy.body.length <= kImageMax ? 3 : 0;
    }
}

// A program clears the clipboard first, which counts as the change, and then writes the text and the marks one after the other. So it gets a moment, and
// more of them while there is nothing yet.
static const int64_t kSettle = 80 * NSEC_PER_MSEC;
static const int kSettleTries = 6;

static void read_soon(VeinCopied *copy, dispatch_source_t timer, int tries) {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, kSettle), dispatch_get_main_queue(), ^{
        NSPasteboard *b = vein_board();
        // Switched off, or something newer came. That has its own turn.
        // What Vein put there itself is known already.
        if (dispatch_source_testcancel(timer) || b.changeCount != copy.change || copy.change == g_own) return;
        if (b.types.count == 0 && tries < kSettleTries) { read_soon(copy, timer, tries + 1); return; }
        if (!is_private(b)) read_into(copy, b);
        if (b.changeCount != copy.change) return;
        // The marks can have come while it was read.
        if (is_private(b) || copy.kind == 0) { copy.kind = COPY_UNKEPT; copy.body = nil; }
        os_unfair_lock_lock(&g_copies_lock);
        if (!g_copies) g_copies = [NSMutableArray array];
        if (g_copies.count < 8) [g_copies addObject:copy];
        os_unfair_lock_unlock(&g_copies_lock);
        vein_post(EV_CLIP);
    });
}

// Takes the oldest copy that was read. 0 when there is nothing to keep, 1 text, 2 files (one path per line), 3 an image, 4 one that is not kept.
uint32_t vein_clip_take(void) {
    @autoreleasepool {
        g_text = nil;
        g_app = nil;
        g_app_id = nil;
        g_prev_app_id = nil;
        os_unfair_lock_lock(&g_copies_lock);
        VeinCopied *copy = g_copies.firstObject;
        if (copy) [g_copies removeObjectAtIndex:0];
        BOOL more = g_copies.count > 0;
        os_unfair_lock_unlock(&g_copies_lock);
        if (more) vein_post(EV_CLIP);
        if (!copy) return 0;
        if (copy.change == g_own) return 0;
        if (copy.kind == COPY_UNKEPT) return COPY_UNKEPT;
        g_app = copy.app;
        g_app_id = copy.appId;
        g_prev_app_id = copy.prevId;
        if (copy.kind == 3) return hold_image(copy.body) ? 3 : COPY_UNKEPT;
        g_text = copy.body;
        return copy.kind;
    }
}

// Copies the text (0), the app's name (1), its identifier (2), or the just-left app (3) into `out`; returns the full length.
uint64_t vein_clip_get(uint32_t which, uint8_t *out, size_t room) {
    NSData *data = which == 0 ? g_text : which == 1 ? g_app : which == 2 ? g_app_id : g_prev_app_id;
    if (out && room >= data.length && data.length > 0) memcpy(out, data.bytes, data.length);
    return data.length;
}

// The files on the clipboard now, one path a line. The history is not touched.
uint64_t vein_copied_files(uint8_t *out, size_t room) {
    __block NSData *data = nil;
    vein_on_main(^{ data = [[paths_on(vein_board()) componentsJoinedByString:@"\n"] dataUsingEncoding:NSUTF8StringEncoding]; });
    if (out && data.length > 0 && room >= data.length) memcpy(out, data.bytes, data.length);
    return data.length;
}

// Does `work` on the main thread and waits for it, but not for ever: the main thread may be waiting for this one, when Vein quits.
void vein_on_main(dispatch_block_t work) {
    if (NSThread.isMainThread) { @autoreleasepool { work(); } return; }
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    // Whoever comes first decides, so that nothing is written into a call that has ended.
    __block _Atomic int taken = 0;
    dispatch_async(dispatch_get_main_queue(), ^{
        if (atomic_exchange(&taken, 1) == 0) @autoreleasepool { work(); }
        dispatch_semaphore_signal(done);
    });
    if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)) != 0 && atomic_exchange(&taken, 1) != 0) dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
}

// Draws `image` into a box of `side` pixels, or at its own shape within `side`, as plain RGBA.
static NSMutableData *pixels(CGImageRef image, size_t w, size_t h, size_t box_w, size_t box_h) {
    NSMutableData *data = [NSMutableData dataWithLength:box_w * box_h * 4];
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(data.mutableBytes, box_w, box_h, 8, box_w * 4, space, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(space);
    if (!c) return nil;
    CGContextDrawImage(c, CGRectMake((CGFloat)(box_w - w) / 2, (CGFloat)(box_h - h) / 2, w, h), image);
    CGContextRelease(c);
    uint8_t *p = data.mutableBytes;
    for (size_t i = 0; i < data.length; i += 4) {
        uint32_t a = p[i + 3];
        if (a == 0 || a == 255) continue;
        for (int k = 0; k < 3; k++) p[i + k] = (uint8_t)MIN(255u, (p[i + k] * 255u + a / 2) / a);
    }
    return data;
}

static CGImageRef scaled(CGImageSourceRef source, size_t side) CF_RETURNS_RETAINED {
    NSDictionary *how = @{ (id)kCGImageSourceCreateThumbnailFromImageAlways : @YES, (id)kCGImageSourceThumbnailMaxPixelSize : @(side),
                           (id)kCGImageSourceCreateThumbnailWithTransform : @YES };
    return CGImageSourceCreateThumbnailAtIndex(source, 0, (__bridge CFDictionaryRef)how);
}

static NSString *path_of(const uint8_t *s, size_t n) { return [[NSString alloc] initWithBytes:s length:n encoding:NSUTF8StringEncoding]; }

// Writes the image that was read as a PNG, and a picture of 72 by 72 pixels for the list beside it.
// Returns its width and height in one number, or 0.
uint64_t vein_clip_save_image(const uint8_t *s, size_t n, const uint8_t *t, size_t m) {
    @autoreleasepool {
        NSString *dst = path_of(s, n);
        NSString *thumb = path_of(t, m);
        if (dst.length == 0 || thumb.length == 0) { drop_newest_image(); return 0; }
        NSData *data = take_image();
        CGImageSourceRef source = data ? CGImageSourceCreateWithData((__bridge CFDataRef)data, NULL) : NULL;
        if (!source) return 0;
        uint64_t size = 0;
        NSDictionary *facts = (__bridge_transfer NSDictionary *)CGImageSourceCopyPropertiesAtIndex(source, 0, NULL);
        uint64_t w = [facts[(id)kCGImagePropertyPixelWidth] unsignedLongLongValue], h = [facts[(id)kCGImagePropertyPixelHeight] unsignedLongLongValue];
        NSURL *url = [NSURL fileURLWithPath:dst];
        CGImageDestinationRef out = CGImageDestinationCreateWithURL((__bridge CFURLRef)url, CFSTR("public.png"), 1, NULL);
        if (out) {
            CGImageDestinationAddImageFromSource(out, source, 0, NULL);
            if (CGImageDestinationFinalize(out) && w > 0 && h > 0 && w <= 0xffffffffULL && h <= 0xffffffffULL) size = w << 32 | h;
            CFRelease(out);
        }
        CGImageRef small = scaled(source, 72);
        if (small) {
            [pixels(small, CGImageGetWidth(small), CGImageGetHeight(small), 72, 72) writeToFile:thumb atomically:YES];
            CGImageRelease(small);
        }
        CFRelease(source);
        for (NSString *made in @[ dst, thumb ]) chmod(made.fileSystemRepresentation, 0600);
        return size;
    }
}

// The image at a path, at most `side` pixels, as RGBA in `out`. Returns width and height in one number, or 0.
uint64_t vein_clip_picture(const uint8_t *s, size_t n, uint32_t side, uint8_t *out, size_t room) {
    @autoreleasepool {
        NSString *path = path_of(s, n);
        if (path.length == 0 || !out) return 0;
        CGImageSourceRef source = CGImageSourceCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:path], NULL);
        CGImageRef image = source ? scaled(source, side) : NULL;
        if (source) CFRelease(source);
        if (!image) return 0;
        size_t w = CGImageGetWidth(image), h = CGImageGetHeight(image);
        NSData *data = (w <= 8192 && h <= 8192 && w * h * 4 <= room) ? pixels(image, w, h, w, h) : nil;
        CGImageRelease(image);
        if (!data) return 0;
        memcpy(out, data.bytes, data.length);
        return (uint64_t)w << 32 | h;
    }
}

int32_t vein_copy(const uint8_t *s, size_t n) {
    @autoreleasepool {
        NSString *text = path_of(s, n);
        if (!text) return 0;
        NSPasteboard *b = vein_board();
        [b clearContents];
        BOOL ok = [b setString:text forType:NSPasteboardTypeString];
        if (ok) g_own = b.changeCount;
        return ok ? 1 : 0;
    }
}

// The mark that clipboard programs agreed on for what must not be kept.
int32_t vein_copy_secret(const uint8_t *s, size_t n) {
    @autoreleasepool {
        NSString *text = path_of(s, n);
        if (!text) return 0;
        NSPasteboard *b = vein_board();
        // Text and mark arrive together, so that nobody sees the one without the other.
        NSPasteboardItem *both = [NSPasteboardItem new];
        if (![both setString:text forType:NSPasteboardTypeString] || ![both setString:@"" forType:@"org.nspasteboard.ConcealedType"]) return 0;
        // Not to the user's other devices either.
        [b prepareForNewContentsWithOptions:NSPasteboardContentsCurrentHostOnly];
        BOOL ok = [b writeObjects:@[both]];
        if (ok) g_own = b.changeCount;
        return ok ? 1 : 0;
    }
}

int32_t vein_clip_put_files(const uint8_t *s, size_t n) {
    @autoreleasepool {
        NSString *list = path_of(s, n);
        if (list.length == 0) return 0;
        NSMutableArray *urls = [NSMutableArray array];
        for (NSString *path in [list componentsSeparatedByString:@"\n"])
            if (path.length > 0 && [NSFileManager.defaultManager fileExistsAtPath:path]) [urls addObject:[NSURL fileURLWithPath:path]];
        if (urls.count == 0) return 0;
        NSPasteboard *b = vein_board();
        [b clearContents];
        BOOL ok = [b writeObjects:urls];
        if (ok) g_own = b.changeCount;
        return ok ? 1 : 0;
    }
}

int32_t vein_clip_put_image(const uint8_t *s, size_t n) {
    @autoreleasepool {
        NSString *path = path_of(s, n);
        if (path.length == 0) return 0;
        NSData *data = [NSData dataWithContentsOfFile:path];
        // Every app reads PNG, so other kinds become one.
        if (data.length > 8 && memcmp(data.bytes, "\x89PNG", 4) != 0) {
            CGImageSourceRef source = CGImageSourceCreateWithData((__bridge CFDataRef)data, NULL);
            NSDictionary *facts = source ? (__bridge_transfer NSDictionary *)CGImageSourceCopyPropertiesAtIndex(source, 0, NULL) : nil;
            NSUInteger side = MAX([facts[(id)kCGImagePropertyPixelWidth] unsignedIntegerValue], [facts[(id)kCGImagePropertyPixelHeight] unsignedIntegerValue]);
            CGImageRef image = side > 0 && side <= 16384 ? scaled(source, side) : NULL;
            NSMutableData *png = [NSMutableData data];
            CGImageDestinationRef to = image ? CGImageDestinationCreateWithData((__bridge CFMutableDataRef)png, CFSTR("public.png"), 1, NULL) : NULL;
            if (to) CGImageDestinationAddImage(to, image, NULL);
            data = to && CGImageDestinationFinalize(to) ? png : nil;
            if (to) CFRelease(to);
            CGImageRelease(image);
            if (source) CFRelease(source);
        }
        if (!data) return 0;
        NSPasteboard *b = vein_board();
        [b clearContents];
        BOOL ok = [b setData:data forType:NSPasteboardTypePNG];
        if (ok) g_own = b.changeCount;  // It is in the history already.
        return ok ? 1 : 0;
    }
}
