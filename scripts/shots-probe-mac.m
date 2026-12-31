// Checks the native code of captures that can be checked without looking at the screen: codes in pictures it makes itself, and what the
// recorder answers when there is nothing to stop or nowhere to write. It never records.
#import <AppKit/AppKit.h>
#import <CoreImage/CoreImage.h>
#import <ImageIO/ImageIO.h>

uint32_t vein_shot_can(void);
uint32_t vein_shot_access(uint32_t ask);
uint64_t vein_shot_front(uint8_t *out, size_t room);
uint64_t vein_picture_codes(const uint8_t *s, size_t n, uint8_t *out, size_t room);
uint32_t vein_picked_colour(void);
int32_t vein_film_start(const uint8_t *p, size_t pn, const uint8_t *a, size_t an);
uint32_t vein_film_on(void);
int32_t vein_film_stop(void);
void vein_post(uint32_t event) { (void)event; }

#define S(x) (const uint8_t *)(x).UTF8String, strlen((x).UTF8String)

static int bad;
static void check(NSString *what, BOOL ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what.UTF8String); if (!ok) bad = 1; }

static NSString *codes(NSString *path) {
    uint8_t out[8192];
    uint64_t n = vein_picture_codes(S(path), out, sizeof out);
    return n && n <= sizeof out ? [[NSString alloc] initWithBytes:out length:n encoding:NSUTF8StringEncoding] : @"";
}

// White, with these codes beside each other.
static void draw(NSString *path, NSArray<NSString *> *say) {
    size_t side = 300, w = side * MAX(1u, say.count);
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(NULL, w, side, 8, 0, space, (CGBitmapInfo)kCGImageAlphaNoneSkipLast);
    CGColorSpaceRelease(space);
    CGContextSetRGBFillColor(c, 1, 1, 1, 1);
    CGContextFillRect(c, CGRectMake(0, 0, w, side));
    CGContextSetInterpolationQuality(c, kCGInterpolationNone);
    CIContext *ci = [CIContext context];
    for (NSUInteger i = 0; i < say.count; i++) {
        CIFilter *f = [CIFilter filterWithName:@"CIQRCodeGenerator"];
        [f setValue:[say[i] dataUsingEncoding:NSUTF8StringEncoding] forKey:@"inputMessage"];
        CGImageRef q = [ci createCGImage:f.outputImage fromRect:f.outputImage.extent];
        CGContextDrawImage(c, CGRectMake(i * side + 40, 40, side - 80, side - 80), q);
        CGImageRelease(q);
    }
    CGImageRef image = CGBitmapContextCreateImage(c);
    CGContextRelease(c);
    CGImageDestinationRef to = CGImageDestinationCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:path], CFSTR("public.png"), 1, NULL);
    CGImageDestinationAddImage(to, image, NULL);
    CGImageDestinationFinalize(to);
    CFRelease(to);
    CGImageRelease(image);
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc < 2) return 2;
        NSString *dir = @(argv[1]), *one = [dir stringByAppendingPathComponent:@"one.png"], *two = [dir stringByAppendingPathComponent:@"two é.png"], *none = [dir stringByAppendingPathComponent:@"none.png"];
        draw(one, @[ @"https://example.org/orchid?a=1&b=2" ]);
        draw(two, @[ @"left ✓", @"right" ]);
        draw(none, @[]);
        check(@"a code is read as it was written", [codes(one) isEqualToString:@"https://example.org/orchid?a=1&b=2"]);
        NSSet *both = [NSSet setWithArray:[codes(two) componentsSeparatedByString:@"\n"]];
        check(@"two codes give two lines, whatever is in their letters", [both isEqualToSet:[NSSet setWithArray:@[ @"left ✓", @"right" ]]]);
        check(@"a picture without a code gives nothing", codes(none).length == 0);
        check(@"a missing file and an empty path give nothing", codes(@"/nowhere/x.png").length == 0 && codes(@"").length == 0);
        uint8_t small[4] = { 7, 7, 7, 7 };
        check(@"too little room is told and not written over", vein_picture_codes(S(one), small, 4) == 34 && small[0] == 7);
        check(@"no colour was picked", vein_picked_colour() == 0);
        check(@"stopping without a recording is answered at once", vein_film_stop() == 0 && vein_film_on() == 0);
        check(@"a recording never writes over a file, or without a path", vein_film_start(S(one), S(@"0 0 20 20")) != 1 && vein_film_start(S(@""), S(@"")) != 1 && vein_film_on() == 0);
        check(@"what this system can do does not depend on a permission", (vein_shot_can() & 7) == 7 && vein_shot_access(0) <= 1);
        uint8_t area[128];
        uint64_t n = vein_shot_front(area, sizeof area);
        NSString *text = n && n <= sizeof area ? [[NSString alloc] initWithBytes:area length:n encoding:NSUTF8StringEncoding] : @"0 0 0 0";
        check(@"the window in front is four numbers", [text componentsSeparatedByString:@" "].count == 4);
    }
    return bad;
}
