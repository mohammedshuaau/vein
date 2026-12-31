// Recording the screen through ScreenCaptureKit, inside Vein. A program that records on its own would go on filming if Vein ended, and
// this cannot. Vein's own windows are left out. The framework is loaded when it is first needed.
#import "vein_mac.h"
#import <AVFoundation/AVFoundation.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#include <dlfcn.h>
#include <stdatomic.h>

enum { STARTED = 1, FAILED = 0, REFUSED = -1, IMPOSSIBLE = -2 };

static _Atomic uint32_t g_on;

BOOL vein_film_ready(void) {
    if (@available(macOS 15.0, *)) return YES;
    return NO;
}

API_AVAILABLE(macos(15.0))
@interface VeinFilm : NSObject <SCRecordingOutputDelegate, SCStreamDelegate>
@property (nonatomic, strong) SCStream *stream;
@property (nonatomic, strong) SCRecordingOutput *output;
@property (nonatomic, strong) dispatch_semaphore_t began, ended;
@property (atomic) BOOL good;
@end

@implementation VeinFilm
- (void)recordingOutputDidStartRecording:(SCRecordingOutput *)output { (void)output; self.good = YES; atomic_store(&g_on, 1); dispatch_semaphore_signal(self.began); }
- (void)recordingOutput:(SCRecordingOutput *)output didFailWithError:(NSError *)error {
    (void)output; (void)error;
    self.good = NO;
    atomic_store(&g_on, 0);
    dispatch_semaphore_signal(self.began);
    dispatch_semaphore_signal(self.ended);
}
- (void)recordingOutputDidFinishRecording:(SCRecordingOutput *)output { (void)output; atomic_store(&g_on, 0); dispatch_semaphore_signal(self.ended); }
// The user can also end it from the menu bar of the system, and a display can go away.
- (void)stream:(SCStream *)stream didStopWithError:(NSError *)error { (void)stream; (void)error; atomic_store(&g_on, 0); }
@end

static id g_film;

static BOOL wait_for(dispatch_semaphore_t s, int seconds) { return dispatch_semaphore_wait(s, dispatch_time(DISPATCH_TIME_NOW, seconds * (int64_t)NSEC_PER_SEC)) == 0; }

API_AVAILABLE(macos(15.0))
static SCShareableContent *what_is_open(void) {
    __block SCShareableContent *all = nil;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    [NSClassFromString(@"SCShareableContent") getShareableContentExcludingDesktopWindows:NO onScreenWindowsOnly:NO completionHandler:^(SCShareableContent *found, NSError *error) {
        (void)error;
        all = found;
        dispatch_semaphore_signal(done);
    }];
    return wait_for(done, 10) ? all : nil;
}

// `area` is `x y w h` in points from the top left of the main display, or empty for the display with the pointer. Not for the main thread.
int32_t vein_film_start(const uint8_t *p, size_t pn, const uint8_t *a, size_t an) {
    if (@available(macOS 15.0, *)) {
        @autoreleasepool {
            if (g_film) return FAILED;
            if (!CGPreflightScreenCaptureAccess()) return REFUSED;
            dlopen("/System/Library/Frameworks/ScreenCaptureKit.framework/ScreenCaptureKit", RTLD_LAZY);
            NSString *path = [[NSString alloc] initWithBytes:p length:pn encoding:NSUTF8StringEncoding];
            NSArray<NSString *> *n = [[[NSString alloc] initWithBytes:a length:an encoding:NSUTF8StringEncoding] componentsSeparatedByString:@" "];
            if (path.length == 0 || [NSFileManager.defaultManager fileExistsAtPath:path]) return FAILED;
            if (!NSClassFromString(@"SCRecordingOutput")) return IMPOSSIBLE;
            // Also what is hidden: Vein is hidden now, and has to be found to be left out.
            SCShareableContent *all = what_is_open();
            if (!all) return FAILED;
            CGRect area = n.count == 4 ? CGRectMake(n[0].intValue, n[1].intValue, n[2].intValue, n[3].intValue) : CGRectNull;
            CGEventRef now = CGEventCreate(NULL);
            CGPoint pointer = now ? CGEventGetLocation(now) : CGPointZero;
            if (now) CFRelease(now);
            CGPoint want = CGRectIsNull(area) ? pointer : CGPointMake(CGRectGetMidX(area), CGRectGetMidY(area));
            SCDisplay *display = all.displays.firstObject;
            for (SCDisplay *d in all.displays) if (CGRectContainsPoint(d.frame, want)) display = d;
            if (!display) return FAILED;
            CGRect part = CGRectIsNull(area) ? display.frame : CGRectIntersection(area, display.frame);
            if (CGRectIsNull(part) || part.size.width < 16 || part.size.height < 16) return FAILED;
            NSMutableArray *own = [NSMutableArray array];
            for (SCRunningApplication *app in all.applications) if (app.processID == getpid()) [own addObject:app];
            SCContentFilter *filter = [[NSClassFromString(@"SCContentFilter") alloc] initWithDisplay:display excludingApplications:own exceptingWindows:@[]];
            SCStreamConfiguration *how = [[NSClassFromString(@"SCStreamConfiguration") alloc] init];
            // Sides of a video have to be even, and more than 4096 pixels do not play everywhere.
            CGFloat scale = filter.pointPixelScale, long_side = MAX(part.size.width, part.size.height) * scale;
            if (long_side > 4096) scale *= 4096 / long_side;
            how.width = (size_t)(part.size.width * scale) / 2 * 2;
            how.height = (size_t)(part.size.height * scale) / 2 * 2;
            how.sourceRect = CGRectOffset(part, -display.frame.origin.x, -display.frame.origin.y);
            how.minimumFrameInterval = (CMTime){ 1, 30, kCMTimeFlags_Valid, 0 };
            how.showsCursor = YES;
            how.capturesAudio = NO;
            SCRecordingOutputConfiguration *file = [[NSClassFromString(@"SCRecordingOutputConfiguration") alloc] init];
            file.outputURL = [NSURL fileURLWithPath:path];
            file.outputFileType = @"public.mpeg-4";
            file.videoCodecType = @"avc1";
            VeinFilm *film = [VeinFilm new];
            film.began = dispatch_semaphore_create(0);
            film.ended = dispatch_semaphore_create(0);
            film.stream = [[NSClassFromString(@"SCStream") alloc] initWithFilter:filter configuration:how delegate:film];
            film.output = [[NSClassFromString(@"SCRecordingOutput") alloc] initWithConfiguration:file delegate:film];
            if (![film.stream addRecordingOutput:film.output error:NULL]) return FAILED;
            g_film = film;
            [film.stream startCaptureWithCompletionHandler:^(NSError *error) { if (error) dispatch_semaphore_signal(film.began); }];
            if (wait_for(film.began, 10) && film.good) return STARTED;
            [film.stream stopCaptureWithCompletionHandler:^(NSError *error) { (void)error; }];
            atomic_store(&g_on, 0);
            g_film = nil;
            return FAILED;
        }
    }
    return IMPOSSIBLE;
}

uint32_t vein_film_on(void) { return atomic_load(&g_on); }

// Ends it and waits until the file is whole. 1 when it is.
int32_t vein_film_stop(void) {
    if (@available(macOS 15.0, *)) {
        VeinFilm *film = g_film;
        if (!film) return 0;
        [film.stream stopCaptureWithCompletionHandler:^(NSError *error) { (void)error; }];
        BOOL whole = wait_for(film.ended, 15);
        atomic_store(&g_on, 0);
        g_film = nil;
        return whole && film.good ? 1 : 0;
    }
    return 0;
}
