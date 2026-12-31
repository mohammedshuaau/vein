// Checks the picture, PDF and text code that ships, on files it makes itself in the folder it is given.
#import <AppKit/AppKit.h>
#import <ImageIO/ImageIO.h>
#import <PDFKit/PDFKit.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/xattr.h>

uint32_t vein_media_stop(uint32_t how);
uint64_t vein_picture_facts(const uint8_t *s, size_t n, uint8_t *out, size_t room);
int32_t vein_picture_make(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn, const uint8_t *p, size_t pn);
int32_t vein_pdf_make(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn, const uint8_t *p, size_t pn);
int32_t vein_words_make(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn);
int32_t vein_document_make(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn);
int32_t vein_carry_origin(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn);
int32_t vein_land_new(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn);
int32_t vein_loosen(const uint8_t *s, size_t n);
int32_t vein_pdf_pages(const uint8_t *s, size_t n);
int32_t vein_move_new(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn);

#define S(x) (const uint8_t *)(x).UTF8String, strlen((x).UTF8String)

static int bad;
static void check(NSString *what, BOOL ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what.UTF8String); if (!ok) bad = 1; }

static NSString *facts(NSString *path) {
    uint8_t out[8192];
    uint64_t n = vein_picture_facts(S(path), out, sizeof out);
    return n && n <= sizeof out ? [[NSString alloc] initWithBytes:out length:n encoding:NSUTF8StringEncoding] : @"";
}

// The colour at a point counted from the top left: r, g, b, y or w for white, and - for anything else.
static char colour(NSString *path, size_t x, size_t y) {
    CGImageSourceRef source = CGImageSourceCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:path], NULL);
    CGImageRef image = source ? CGImageSourceCreateImageAtIndex(source, 0, NULL) : NULL;
    if (source) CFRelease(source);
    if (!image) return '?';
    uint8_t p[4] = { 0 };
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(p, 1, 1, 8, 4, space, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(space);
    CGContextDrawImage(c, CGRectMake(-(CGFloat)x, -(CGFloat)(CGImageGetHeight(image) - 1 - y), CGImageGetWidth(image), CGImageGetHeight(image)), image);
    CGContextRelease(c);
    CGImageRelease(image);
    int r = p[0] > 180, g = p[1] > 130, b = p[2] > 180;
    return p[3] < 40 ? 'x' : r && g && b ? 'w' : r && g ? 'y' : r ? 'r' : g ? 'g' : b ? 'b' : '-';
}

// Corners in reading order.
static NSString *corners(NSString *path, size_t w, size_t h) {
    return [NSString stringWithFormat:@"%c%c%c%c", colour(path, w / 8, h / 8), colour(path, w - w / 8, h / 8), colour(path, w / 8, h - h / 8), colour(path, w - w / 8, h - h / 8)];
}

// 80 by 60 with a colour in each quarter: red and green above, blue and yellow below.
static void make_picture(NSString *path, NSString *type, int orientation, BOOL clear) {
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(NULL, 80, 60, 8, 0, space, (CGBitmapInfo)(clear ? kCGImageAlphaPremultipliedLast : kCGImageAlphaNoneSkipLast));
    CGColorSpaceRelease(space);
    double all[4][3] = { { 1, 0, 0 }, { 0, 0.8, 0 }, { 0, 0, 1 }, { 1, 0.9, 0 } };
    for (int i = clear ? 1 : 0; i < 4; i++) {
        CGContextSetRGBFillColor(c, all[i][0], all[i][1], all[i][2], 1);
        CGContextFillRect(c, CGRectMake(i % 2 * 40, i < 2 ? 30 : 0, 40, 30));
    }
    CGImageRef image = CGBitmapContextCreateImage(c);
    CGContextRelease(c);
    CGImageDestinationRef to = CGImageDestinationCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:path], (__bridge CFStringRef)type, 1, NULL);
    NSDictionary *with = @{
        (id)kCGImagePropertyOrientation : @(orientation), (id)kCGImageDestinationLossyCompressionQuality : @1,
        (id)kCGImagePropertyTIFFDictionary : @{ (id)kCGImagePropertyTIFFMake : @"Orchid", (id)kCGImagePropertyTIFFModel : @"One" },
        (id)kCGImagePropertyExifDictionary : @{ (id)kCGImagePropertyExifDateTimeOriginal : @"2026:01:02 03:04:05" },
        (id)kCGImagePropertyGPSDictionary : @{ (id)kCGImagePropertyGPSLatitude : @4.175, (id)kCGImagePropertyGPSLatitudeRef : @"N", (id)kCGImagePropertyGPSLongitude : @73.5, (id)kCGImagePropertyGPSLongitudeRef : @"E" }
    };
    CGImageDestinationAddImage(to, image, (__bridge CFDictionaryRef)with);
    CGImageDestinationFinalize(to);
    CFRelease(to);
    CGImageRelease(image);
}

static void make_text_picture(NSString *path, NSString *words, CGSize size) {
    NSImage *image = [NSImage imageWithSize:size flipped:NO drawingHandler:^BOOL(NSRect r) {
        [NSColor.whiteColor setFill]; NSRectFill(r);
        [words drawAtPoint:NSMakePoint(30, 60) withAttributes:@{ NSFontAttributeName : [NSFont systemFontOfSize:40], NSForegroundColorAttributeName : NSColor.blackColor }];
        return YES;
    }];
    NSBitmapImageRep *rep = [NSBitmapImageRep imageRepWithData:image.TIFFRepresentation];
    [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:path atomically:YES];
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc != 2) return 2;
        NSString *dir = @(argv[1]);
        NSString *(^at)(NSString *) = ^(NSString *name) { return [dir stringByAppendingPathComponent:name]; };
        make_picture(at(@"a.jpg"), @"public.jpeg", 1, NO);
        NSString *said = facts(at(@"a.jpg"));
        check(@"a picture says its size, camera, time and place", [said hasPrefix:@"size\t80\t60\t1\t0\n"] && [said containsString:@"Camera\tOrchid One"] && [said containsString:@"Taken\t2026:01:02"] && [said containsString:@"4.17500 N, 73.50000 E"]);
        // Each way a camera can store a picture has to come out as it is meant to be seen.
        NSArray *seen = @[ @"rgby", @"gryb", @"ybgr", @"byrg", @"rbgy", @"bryg", @"ygbr", @"gyrb" ];
        NSMutableArray *want = [NSMutableArray array];
        for (NSString *s in seen) [want addObject:[s stringByReplacingOccurrencesOfString:@" " withString:@""]];
        BOOL all = YES;
        for (int o = 1; o <= 8; o++) {
            NSString *from = at([NSString stringWithFormat:@"o%d.jpg", o]), *to = at([NSString stringWithFormat:@"o%d.png", o]);
            make_picture(from, @"public.jpeg", o, NO);
            size_t w = o >= 5 ? 60 : 80, h = o >= 5 ? 80 : 60;
            NSString *plan = [NSString stringWithFormat:@"0 0 %zu %zu 0 %zu %zu 92 0", w, h, w, h];
            int32_t r = vein_picture_make(S(from), S(to), S(plan));
            NSString *got = corners(to, w, h);
            if (r != 1 || ![got isEqualToString:want[o - 1]] || ![facts(to) hasPrefix:[NSString stringWithFormat:@"size\t%zu\t%zu\t", w, h]]) { all = NO; printf("     orientation %d: %d %s\n", o, r, got.UTF8String); }
        }
        check(@"pictures stored on their side or mirrored come out upright", all);
        struct { const char *name, *plan, *want; size_t w, h; } turns[] = {
            { "right", "0 0 80 60 1 60 80 92 0", "bryg", 60, 80 }, { "half", "0 0 80 60 2 80 60 92 0", "ybgr", 80, 60 }, { "left", "0 0 80 60 3 60 80 92 0", "gyrb", 60, 80 },
            { "mirror", "0 0 80 60 4 80 60 92 0", "gryb", 80, 60 }, { "flip", "0 0 80 60 5 80 60 92 0", "byrg", 80, 60 }, { "cut", "40 0 40 60 0 40 60 92 0", "ggyy", 40, 60 }, { "small", "0 0 80 60 0 40 30 92 0", "rgby", 40, 30 }
        };
        for (size_t i = 0; i < sizeof turns / sizeof *turns; i++) {
            NSString *to = at([NSString stringWithFormat:@"t%zu.png", i]);
            int32_t r = vein_picture_make(S(at(@"a.jpg")), S(to), S(@(turns[i].plan)));
            NSString *got = corners(to, turns[i].w, turns[i].h);
            check([NSString stringWithFormat:@"%s: %@", turns[i].name, got], r == 1 && [got isEqualToString:@(turns[i].want)]);
        }
        check(@"what the camera wrote stays when a picture is made smaller", vein_picture_make(S(at(@"a.jpg")), S(at(@"k.jpg")), S(@"0 0 80 60 0 40 30 92 0")) == 1 && [facts(at(@"k.jpg")) containsString:@"Orchid"]);
        for (NSString *end in @[ @"jpg", @"png", @"heic", @"tiff" ]) {
            NSString *to = at([@"clean." stringByAppendingString:end]);
            int32_t r = vein_picture_make(S(at(@"a.jpg")), S(to), S(@"0 0 80 60 0 80 60 95 1"));
            NSData *raw = [NSData dataWithContentsOfFile:to];
            BOOL gone = [raw rangeOfData:[@"Orchid" dataUsingEncoding:NSUTF8StringEncoding] options:0 range:NSMakeRange(0, raw.length)].location == NSNotFound;
            check([NSString stringWithFormat:@"nothing personal is left in a clean %@", end], r == 1 && gone && ![facts(to) containsString:@"fact\t"]);
        }
        make_picture(at(@"clear.png"), @"public.png", 1, YES);
        vein_picture_make(S(at(@"clear.png")), S(at(@"clear2.png")), S(@"0 0 80 60 0 80 60 92 0"));
        vein_picture_make(S(at(@"clear.png")), S(at(@"clear.jpg")), S(@"0 0 80 60 0 80 60 92 0"));
        check(@"see-through parts stay in PNG and turn white in JPEG", colour(at(@"clear2.png"), 5, 5) == 'x' && colour(at(@"clear.jpg"), 5, 5) == 'w');
        check(@"a file that is there is never replaced", vein_picture_make(S(at(@"a.jpg")), S(at(@"k.jpg")), S(@"0 0 80 60 0 40 30 92 0")) == -1);
        [@"no picture" writeToFile:at(@"bad.jpg") atomically:YES encoding:NSUTF8StringEncoding error:NULL];
        check(@"what is no picture is refused", vein_picture_make(S(at(@"bad.jpg")), S(at(@"bad2.jpg")), S(@"0 0 80 60 0 40 30 92 0")) == 0 && facts(at(@"bad.jpg")).length == 0);

        make_text_picture(at(@"one.png"), @"Orchid garden", CGSizeMake(500, 180));
        make_text_picture(at(@"two.png"), @"Second page", CGSizeMake(500, 180));
        for (NSString *n in @[ @"one", @"two" ]) {
            NSString *size = facts(at([n stringByAppendingString:@".png"]));
            NSArray *f = [size componentsSeparatedByString:@"\t"];
            NSString *plan = [NSString stringWithFormat:@"0 0 %@ %@ 0 %@ %@ 90 0", f[1], f[2], f[1], f[2]];
            vein_picture_make(S(at([n stringByAppendingString:@".png"])), S(at([n stringByAppendingString:@".pdf"])), S(plan));
        }
        NSString *both = [NSString stringWithFormat:@"%@\n%@", at(@"one.pdf"), at(@"two.pdf")];
        check(@"two PDFs become one", vein_pdf_make(S(both), S(at(@"both.pdf")), S(@"merge")) == 1 && vein_pdf_pages(S(at(@"both.pdf"))) == 2);
        check(@"pages come out in the order asked for", vein_pdf_make(S(at(@"both.pdf")), S(at(@"turned.pdf")), S(@"pages 1 0")) == 1 && vein_pdf_pages(S(at(@"turned.pdf"))) == 2);
        check(@"a page that is not there is refused", vein_pdf_make(S(at(@"both.pdf")), S(at(@"none.pdf")), S(@"pages 7")) == 0);
        check(@"what is no PDF is refused", vein_pdf_pages(S(at(@"bad.jpg"))) == 0 && vein_pdf_make(S(at(@"bad.jpg")), S(at(@"none.pdf")), S(@"merge")) == 0);
        NSString *(^read)(NSString *) = ^(NSString *n) { return [NSString stringWithContentsOfFile:at(n) encoding:NSUTF8StringEncoding error:NULL] ?: @""; };
        check(@"the words of a picture are read", vein_words_make(S(at(@"one.png")), S(at(@"one.txt"))) == 1 && [read(@"one.txt") containsString:@"Orchid garden"]);
        int32_t scan = vein_words_make(S(at(@"turned.pdf")), S(at(@"scan.txt")));
        NSRange first = [read(@"scan.txt") rangeOfString:@"Second page"], second = [read(@"scan.txt") rangeOfString:@"Orchid garden"];
        check(@"and those of a scanned PDF, page by page", scan == 1 && first.location != NSNotFound && second.location != NSNotFound && first.location < second.location);
        check(@"a picture without words says so", vein_words_make(S(at(@"a.jpg")), S(at(@"a.txt"))) == 2);
        vein_media_stop(3);
        vein_media_stop(1);
        check(@"stopping works", vein_words_make(S(at(@"turned.pdf")), S(at(@"stop.txt"))) == -3 && ![NSFileManager.defaultManager fileExistsAtPath:at(@"stop.txt")]);
        vein_media_stop(0);

        // A photo-like picture, large on its page, so that there is something to make lighter.
        CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef c = CGBitmapContextCreate(NULL, 2400, 1800, 8, 2400 * 4, space, (CGBitmapInfo)kCGImageAlphaNoneSkipLast);
        CGColorSpaceRelease(space);
        uint8_t *px = CGBitmapContextGetData(c);
        uint32_t seed = 7;
        for (size_t i = 0; i < 2400u * 1800 * 4; i++) { seed = seed * 1664525u + 1013904223u; px[i] = (uint8_t)((i / 9600) / 8 + (seed >> 27)); }
        CGImageRef noise = CGBitmapContextCreateImage(c);
        CGContextRelease(c);
        CGRect page = CGRectMake(0, 0, 595, 446);
        CGContextRef pdf = CGPDFContextCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:at(@"heavy.pdf")], &page, NULL);
        CGPDFContextBeginPage(pdf, NULL); CGContextDrawImage(pdf, page, noise); CGPDFContextEndPage(pdf); CGPDFContextClose(pdf); CGContextRelease(pdf);
        CGImageRelease(noise);
        int32_t small = vein_pdf_make(S(at(@"heavy.pdf")), S(at(@"light.pdf")), S(@"small"));
        unsigned long long (^size)(NSString *) = ^(NSString *n) { return [[NSFileManager.defaultManager attributesOfItemAtPath:at(n) error:NULL] fileSize]; };
        check([NSString stringWithFormat:@"a heavy PDF becomes lighter: %llu to %llu KB", size(@"heavy.pdf") / 1024, size(@"light.pdf") / 1024], small == 1 && size(@"light.pdf") * 2 < size(@"heavy.pdf") && vein_pdf_pages(S(at(@"light.pdf"))) == 1);

        NSMutableString *long_text = [NSMutableString string];
        for (int i = 1; i <= 120; i++) [long_text appendFormat:@"Line %d of a long letter\n", i];
        NSAttributedString *rich = [[NSAttributedString alloc] initWithString:long_text attributes:@{ NSFontAttributeName : [NSFont systemFontOfSize:14] }];
        [[rich RTFFromRange:NSMakeRange(0, rich.length) documentAttributes:@{}] writeToFile:at(@"letter.rtf") atomically:YES];
        int32_t drawn = vein_document_make(S(at(@"letter.rtf")), S(at(@"letter.pdf")));
        PDFDocument *letter = [[PDFDocument alloc] initWithURL:[NSURL fileURLWithPath:at(@"letter.pdf")]];
        check(@"a letter runs over its pages without losing a line", drawn == 1 && letter.pageCount > 1 && [letter.string containsString:@"Line 1 of"] && [letter.string containsString:@"Line 120 of"]);
        PDFDocument *lock = [[PDFDocument alloc] initWithURL:[NSURL fileURLWithPath:at(@"both.pdf")]];
        [lock writeToFile:at(@"locked.pdf") withOptions:@{ PDFDocumentUserPasswordOption : @"x", PDFDocumentOwnerPasswordOption : @"y" }];
        check(@"a PDF with a password says so", vein_pdf_pages(S(at(@"locked.pdf"))) == -4);

        const char *mark = "com.apple.quarantine", *value = "0081;00000000;Test;";
        NSString *tree = at(@"tree/inner");
        [NSFileManager.defaultManager createDirectoryAtPath:tree withIntermediateDirectories:YES attributes:nil error:NULL];
        [@"x" writeToFile:[tree stringByAppendingPathComponent:@"run.sh"] atomically:YES encoding:NSUTF8StringEncoding error:NULL];
        chmod([tree stringByAppendingPathComponent:@"run.sh"].fileSystemRepresentation, 0555);
        symlink("/etc/hosts", [tree stringByAppendingPathComponent:@"link"].fileSystemRepresentation);
        setxattr(at(@"bad.jpg").fileSystemRepresentation, mark, value, strlen(value), 0, 0);
        char got[64] = { 0 };
        int32_t carried = vein_carry_origin(S(at(@"bad.jpg")), S(at(@"tree")));
        ssize_t n = getxattr([tree stringByAppendingPathComponent:@"run.sh"].fileSystemRepresentation, mark, got, sizeof got, 0, 0);
        struct stat st;
        stat([tree stringByAppendingPathComponent:@"run.sh"].fileSystemRepresentation, &st);
        check(@"files from an archive carry the mark of the archive", carried == 1 && n == (ssize_t)strlen(value) && memcmp(got, value, (size_t)n) == 0 && (st.st_mode & 07777) == 0555 && getxattr("/etc/hosts", mark, NULL, 0, 0, 0) < 0);
        [@"one" writeToFile:at(@"m1.txt") atomically:YES encoding:NSUTF8StringEncoding error:NULL];
        [@"two" writeToFile:at(@"m2.txt") atomically:YES encoding:NSUTF8StringEncoding error:NULL];
        check(@"a move never goes over a file", vein_move_new(S(at(@"m1.txt")), S(at(@"m2.txt"))) == 0 && [read(@"m1.txt") isEqualToString:@"one"] && [read(@"m2.txt") isEqualToString:@"two"]);
        check(@"but goes to a free name, and can change only capitals", vein_move_new(S(at(@"m1.txt")), S(at(@"m3.txt"))) == 1 && vein_move_new(S(at(@"m3.txt")), S(at(@"M3.txt"))) == 1
              && [[NSFileManager.defaultManager contentsOfDirectoryAtPath:dir error:NULL] containsObject:@"M3.txt"] && vein_move_new(S(at(@"gone")), S(at(@"x"))) == -1);
        // Details that no list of the usual ones would name.
        NSString *full = at(@"full.jpg");
        CGImageSourceRef plain = CGImageSourceCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:at(@"clean.jpg")], NULL);
        CGImageDestinationRef more = CGImageDestinationCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:full], CFSTR("public.jpeg"), 1, NULL);
        CGImageDestinationAddImageFromSource(more, plain, 0, (__bridge CFDictionaryRef)@{
            (id)kCGImagePropertyIPTCDictionary : @{ (id)kCGImagePropertyIPTCCity : @"Paris", (id)kCGImagePropertyIPTCKeywords : @[ @"family" ] },
            (id)kCGImagePropertyExifDictionary : @{ (id)kCGImagePropertyExifCameraOwnerName : @"Nadia", (id)kCGImagePropertyExifBodySerialNumber : @"123" }
        });
        CGImageDestinationFinalize(more);
        CFRelease(more);
        CFRelease(plain);
        NSString *listed = facts(full);
        check(@"rare details are noticed too", [listed containsString:@"Also holds"] && [listed containsString:@"City"] && [listed containsString:@"Keywords"] && [listed containsString:@"CameraOwnerName"] && [listed containsString:@"BodySerialNumber"]);
        check(@"and gone from a clean copy", vein_picture_make(S(full), S(at(@"full-clean.jpg")), S(@"0 0 80 60 0 80 60 95 1")) == 1 && ![facts(at(@"full-clean.jpg")) containsString:@"fact\t"]);

        // Something read-only and locked, as a copy of such a thing would be.
        NSString *ro = at(@"work/ro");
        [NSFileManager.defaultManager createDirectoryAtPath:ro withIntermediateDirectories:YES attributes:nil error:NULL];
        [@"x" writeToFile:[ro stringByAppendingPathComponent:@"x"] atomically:YES encoding:NSUTF8StringEncoding error:NULL];
        chflags([ro stringByAppendingPathComponent:@"x"].fileSystemRepresentation, UF_IMMUTABLE);
        chmod(ro.fileSystemRepresentation, 0555);
        chflags(ro.fileSystemRepresentation, UF_IMMUTABLE);
        int32_t landed = vein_land_new(S(ro), S(at(@"landed")));
        lstat(at(@"landed").fileSystemRepresentation, &st);
        check(@"a locked copy lands, still locked", landed == 1 && (st.st_mode & 07777) == 0555 && (st.st_flags & UF_IMMUTABLE));
        check(@"and Vein can remove its own", vein_loosen(S(at(@"landed"))) == 1 && [NSFileManager.defaultManager removeItemAtPath:at(@"landed") error:NULL]);

        // A limit on the size of files stands in for a full disk.
        signal(SIGXFSZ, SIG_IGN);
        struct rlimit was, tight = { 4000, 4000 };
        getrlimit(RLIMIT_FSIZE, &was);
        tight.rlim_max = was.rlim_max;
        setrlimit(RLIMIT_FSIZE, &tight);
        int32_t full1 = vein_document_make(S(at(@"letter.rtf")), S(at(@"f1.pdf"))), full2 = vein_picture_make(S(at(@"one.png")), S(at(@"f2.pdf")), S(@"0 0 1000 360 0 3000 1080 100 0"));
        int32_t full3 = vein_pdf_make(S(at(@"heavy.pdf")), S(at(@"f3.pdf")), S(@"merge")), full4 = vein_picture_make(S(at(@"one.png")), S(at(@"f4.png")), S(@"0 0 1000 360 0 6000 2160 100 0"));
        setrlimit(RLIMIT_FSIZE, &was);
        check([NSString stringWithFormat:@"a full disk is told: %d %d %d %d", full1, full2, full3, full4], full1 == -1 && full2 == -1 && full3 == -1 && full4 == -1);
    }
    return bad;
}
