// Captures: may the screen be read, which window is in front, the codes in a picture, and picking a colour.
#import "vein_mac.h"
#import <Vision/Vision.h>
#include <dlfcn.h>
#include <stdatomic.h>

// The bits of src/shots/shot.blood. Making a GIF needs a program.
uint32_t vein_shot_can(void) { return 1 | 2 | 4 | (vein_film_ready() ? 8 : 0) | 32 | 64 | 128 | 256 | 512; }

// 0 only looks, 1 lets the system ask, which it does once.
uint32_t vein_shot_access(uint32_t ask) {
    if (CGPreflightScreenCaptureAccess()) return 1;
    return ask && CGRequestScreenCaptureAccess() ? 1 : 0;
}

static uint64_t give(NSString *text, uint8_t *out, size_t room) {
    NSData *data = [text dataUsingEncoding:NSUTF8StringEncoding];
    if (out && room >= data.length) memcpy(out, data.bytes, data.length);
    return data.length;
}

// Windows are listed from the front to the back. Only ordinary ones have layer 0, and menus, the dock and overlays have others.
uint64_t vein_shot_front(uint8_t *out, size_t room) {
    @autoreleasepool {
        NSArray *all = (__bridge_transfer NSArray *)CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID);
        pid_t own = getpid();
        for (NSDictionary *w in all) {
            CGRect r;
            if ([w[(id)kCGWindowLayer] intValue] != 0 || [w[(id)kCGWindowOwnerPID] intValue] == own || [w[(id)kCGWindowAlpha] doubleValue] < 0.05) continue;
            if (!CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)w[(id)kCGWindowBounds], &r) || r.size.width < 60 || r.size.height < 60) continue;
            return give([NSString stringWithFormat:@"%d %d %d %d", (int)r.origin.x, (int)r.origin.y, (int)r.size.width, (int)r.size.height], out, room);
        }
        return 0;
    }
}

static NSString *codes_in(CGImageRef image) {
    VNDetectBarcodesRequest *look = [[NSClassFromString(@"VNDetectBarcodesRequest") alloc] init];
    VNImageRequestHandler *handler = [[NSClassFromString(@"VNImageRequestHandler") alloc] initWithCGImage:image options:@{}];
    if (![handler performRequests:@[ look ] error:NULL]) return nil;
    NSMutableOrderedSet *found = [NSMutableOrderedSet orderedSet];
    for (VNBarcodeObservation *code in look.results) if (code.payloadStringValue.length) [found addObject:code.payloadStringValue];
    return [found.array componentsJoinedByString:@"\n"];
}

uint64_t vein_picture_codes(const uint8_t *s, size_t n, uint8_t *out, size_t room) {
    @autoreleasepool {
        NSString *path = [[NSString alloc] initWithBytes:s length:n encoding:NSUTF8StringEncoding];
        if (path.length == 0) return 0;
        dlopen("/System/Library/Frameworks/Vision.framework/Vision", RTLD_LAZY);
        CGImageSourceRef source = CGImageSourceCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:path], NULL);
        // Upright, and not larger than reading needs.
        NSDictionary *how = @{ (id)kCGImageSourceCreateThumbnailFromImageAlways : @YES, (id)kCGImageSourceCreateThumbnailWithTransform : @YES, (id)kCGImageSourceThumbnailMaxPixelSize : @6000 };
        CGImageRef image = source ? CGImageSourceCreateThumbnailAtIndex(source, 0, (__bridge CFDictionaryRef)how) : NULL;
        if (source) CFRelease(source);
        if (!image) return 0;
        NSString *text = codes_in(image);
        CGImageRelease(image);
        return give([text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet] ?: @"", out, room);
    }
}

// What was picked: the colour with a bit above it, 1 above that when nothing was chosen.
static _Atomic uint32_t g_colour;
static NSColorSampler *g_sampler;

int32_t vein_pick_colour(void) {
    if (g_sampler) return 0;
    g_sampler = [NSColorSampler new];
    [g_sampler showSamplerWithSelectionHandler:^(NSColor *picked) {
        NSColor *c = [picked colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
        uint32_t (^part)(CGFloat) = ^(CGFloat x) { return (uint32_t)lround(MIN(1, MAX(0, x)) * 255); };
        atomic_store(&g_colour, c ? 1u << 24 | part(c.redComponent) << 16 | part(c.greenComponent) << 8 | part(c.blueComponent) : 1u << 25);
        g_sampler = nil;
        vein_post(EV_COLOUR);
    }];
    return 1;
}

uint32_t vein_picked_colour(void) { return atomic_exchange(&g_colour, 0); }
