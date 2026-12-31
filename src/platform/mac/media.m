// Pictures for the file tools, through ImageIO. The numbers come from src/media/picture.blood; this file only carries them out.
#import "vein_mac.h"
#import <ImageIO/ImageIO.h>
#include <fcntl.h>
#include <fts.h>
#include <pthread/qos.h>
#include <stdatomic.h>
#include <sys/stat.h>
#include <sys/xattr.h>

enum { DONE = 1, UNREADABLE = 0, UNWRITABLE = -1, STOPPED = -3 };

static _Atomic uint32_t g_stop;

uint32_t vein_media_can(void) { return 1 | 2 | 4 | 8 | 16 | 32 | 256 | 1024; }

static _Thread_local uint32_t t_listens;
static _Atomic uint32_t g_quit;

uint32_t vein_media_stop(uint32_t how) {
    // Many threads use the same code. "Stop" is meant only for the one of the file tools, and quitting for all.
    if (how == 3) t_listens = 1;
    if (how == 4) atomic_store(&g_quit, 1);
    if (how < 2) atomic_store(&g_stop, how);
    return atomic_load(&g_quit) || (t_listens && atomic_load(&g_stop));
}

static NSString *text_of(const uint8_t *s, size_t n) { return [[NSString alloc] initWithBytes:s length:n encoding:NSUTF8StringEncoding]; }

void vein_step_back(void) { pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0); }

// iCloud and other clouds leave only a name here for what was not opened for long. Reading it would fetch it.
uint32_t vein_file_here(const uint8_t *s, size_t n) {
    @autoreleasepool {
        NSString *path = text_of(s, n);
        struct stat st;
        return path.length && lstat(path.fileSystemRepresentation, &st) == 0 && S_ISREG(st.st_mode) && !(st.st_flags & SF_DATALESS);
    }
}

static CGImageSourceRef open_picture(NSString *path) CF_RETURNS_RETAINED {
    if (path.length == 0) return NULL;
    NSDictionary *how = @{ (id)kCGImageSourceShouldCache : @NO };
    return CGImageSourceCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:path], (__bridge CFDictionaryRef)how);
}

static void add_fact(NSMutableString *out, NSString *label, id value) {
    if ([value isKindOfClass:NSArray.class]) value = [value componentsJoinedByString:@", "];
    NSString *text = [[value description] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (text.length == 0) return;
    NSArray *parts = [text componentsSeparatedByCharactersInSet:NSCharacterSet.controlCharacterSet];
    [out appendFormat:@"fact\t%@\t%@\n", label, [parts componentsJoinedByString:@" "]];
}

// Many pictures could have see-through parts and have none.
static BOOL sees_through(CGImageSourceRef source) {
    NSDictionary *how = @{ (id)kCGImageSourceCreateThumbnailFromImageAlways : @YES, (id)kCGImageSourceThumbnailMaxPixelSize : @1024 };
    CGImageRef image = CGImageSourceCreateThumbnailAtIndex(source, 0, (__bridge CFDictionaryRef)how);
    if (!image) return YES;
    size_t w = CGImageGetWidth(image), h = CGImageGetHeight(image);
    NSMutableData *alpha = [NSMutableData dataWithLength:w * h];
    CGContextRef c = CGBitmapContextCreate(alpha.mutableBytes, w, h, 8, w, NULL, (CGBitmapInfo)kCGImageAlphaOnly);
    if (c) CGContextDrawImage(c, CGRectMake(0, 0, w, h), image);
    CGContextRelease(c);
    CGImageRelease(image);
    const uint8_t *p = alpha.bytes;
    for (size_t i = 0; i < alpha.length; i++) if (p[i] < 255) return YES;
    return NO;
}

// Names of details that only describe the picture itself and tell nothing about anyone.
static BOOL tells_nothing(NSString *name) {
    static NSSet *plain;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        plain = [NSSet setWithArray:@[
            @"PixelXDimension", @"PixelYDimension", @"ColorSpace", @"ComponentsConfiguration", @"FlashPixVersion", @"ExifVersion", @"SceneCaptureType", @"Orientation", @"ResolutionUnit",
            @"XResolution", @"YResolution", @"YCbCrPositioning", @"TileLength", @"TileWidth", @"PhotometricInterpretation", @"Compression", @"InterlaceType", @"XPixelsPerMeter", @"YPixelsPerMeter",
            @"sRGBIntent", @"Gamma", @"Chromaticities", @"JFIFVersion", @"IsProgressive", @"DensityUnit", @"XDensity", @"YDensity", @"BitsPerSample", @"SamplesPerPixel", @"ImageWidth", @"ImageLength",
            @"PlanarConfiguration", @"NativeDigitalZoomFactor", @"CompressedBitsPerPixel", @"HasAlpha", @"ICCProfile", @"HeadroomInfo", @"CompositeImage"
        ]];
    });
    return [plain containsObject:name];
}

// Every other detail in the file, by name, so that nothing in it goes unnoticed.
static NSArray *other_details(CGImageSourceRef source, NSDictionary *p, NSString *known) {
    NSMutableOrderedSet *names = [NSMutableOrderedSet orderedSet];
    for (NSString *group in p) {
        if (![p[group] isKindOfClass:NSDictionary.class] || [group isEqualToString:(id)kCGImagePropertyJFIFDictionary]) continue;
        // What a camera maker adds has numbers for names.
        if ([group hasPrefix:@"{Maker"]) { [names addObject:@"Camera maker notes"]; continue; }
        if ([group isEqualToString:(id)kCGImagePropertyGPSDictionary] && [known containsString:@"fact\tPlace"]) continue;
        for (NSString *key in p[group]) if ([key isKindOfClass:NSString.class] && !tells_nothing(key)) [names addObject:key];
    }
    CGImageMetadataRef more = CGImageSourceCopyMetadataAtIndex(source, 0, NULL);
    NSArray *tags = more ? (__bridge_transfer NSArray *)CGImageMetadataCopyTags(more) : nil;
    for (id tag in tags) {
        NSString *name = (__bridge_transfer NSString *)CGImageMetadataTagCopyName((__bridge CGImageMetadataTagRef)tag);
        if (name && !tells_nothing(name)) [names addObject:name];
    }
    if (more) CFRelease(more);
    return names.array;
}

uint64_t vein_picture_facts(const uint8_t *s, size_t n, uint8_t *out, size_t room) {
    @autoreleasepool {
        CGImageSourceRef source = open_picture(text_of(s, n));
        if (!source) return 0;
        size_t count = CGImageSourceGetCount(source);
        NSDictionary *p = count ? (__bridge_transfer NSDictionary *)CGImageSourceCopyPropertiesAtIndex(source, 0, NULL) : nil;
        BOOL clear = [p[(id)kCGImagePropertyHasAlpha] boolValue] && sees_through(source);
        uint64_t w = [p[(id)kCGImagePropertyPixelWidth] unsignedLongLongValue], h = [p[(id)kCGImagePropertyPixelHeight] unsignedLongLongValue];
        if (w == 0 || h == 0) { CFRelease(source); return 0; }
        // From 5 on the picture lies on its side.
        if ([p[(id)kCGImagePropertyOrientation] intValue] >= 5) { uint64_t t = w; w = h; h = t; }
        NSMutableString *text = [NSMutableString stringWithFormat:@"size\t%llu\t%llu\t%zu\t%d\n", w, h, count, clear];
        NSDictionary *tiff = p[(id)kCGImagePropertyTIFFDictionary], *exif = p[(id)kCGImagePropertyExifDictionary], *gps = p[(id)kCGImagePropertyGPSDictionary];
        NSDictionary *iptc = p[(id)kCGImagePropertyIPTCDictionary], *png = p[(id)kCGImagePropertyPNGDictionary];
        add_fact(text, @"Camera", [NSString stringWithFormat:@"%@ %@", tiff[(id)kCGImagePropertyTIFFMake] ?: @"", tiff[(id)kCGImagePropertyTIFFModel] ?: @""]);
        add_fact(text, @"Lens", exif[(id)kCGImagePropertyExifLensModel]);
        add_fact(text, @"Taken", exif[(id)kCGImagePropertyExifDateTimeOriginal] ?: tiff[(id)kCGImagePropertyTIFFDateTime]);
        if (gps[(id)kCGImagePropertyGPSLatitude] && gps[(id)kCGImagePropertyGPSLongitude])
            add_fact(text, @"Place", [NSString stringWithFormat:@"%.5f %@, %.5f %@", [gps[(id)kCGImagePropertyGPSLatitude] doubleValue], gps[(id)kCGImagePropertyGPSLatitudeRef] ?: @"",
                                      [gps[(id)kCGImagePropertyGPSLongitude] doubleValue], gps[(id)kCGImagePropertyGPSLongitudeRef] ?: @""]);
        else if (gps.count > 0) add_fact(text, @"Place", @"Some details");
        add_fact(text, @"Made with", tiff[(id)kCGImagePropertyTIFFSoftware] ?: png[(id)kCGImagePropertyPNGSoftware]);
        add_fact(text, @"Author", tiff[(id)kCGImagePropertyTIFFArtist] ?: iptc[(id)kCGImagePropertyIPTCByline] ?: png[(id)kCGImagePropertyPNGAuthor]);
        add_fact(text, @"Copyright", tiff[(id)kCGImagePropertyTIFFCopyright] ?: iptc[(id)kCGImagePropertyIPTCCopyrightNotice]);
        add_fact(text, @"Says", tiff[(id)kCGImagePropertyTIFFImageDescription] ?: iptc[(id)kCGImagePropertyIPTCCaptionAbstract] ?: exif[(id)kCGImagePropertyExifUserComment] ?: png[(id)kCGImagePropertyPNGDescription]);
        NSArray *others = [other_details(source, p, text) sortedArrayUsingSelector:@selector(compare:)];
        CFRelease(source);
        if (others.count > 0) add_fact(text, @"Also holds", [others subarrayWithRange:NSMakeRange(0, MIN(others.count, 200u))]);
        NSData *data = [text dataUsingEncoding:NSUTF8StringEncoding];
        if (out && room >= data.length) memcpy(out, data.bytes, data.length);
        return data.length;
    }
}

// Where a point of the stored picture, counted from its top left, goes in the upright one.
static CGAffineTransform upright(int how, CGFloat w, CGFloat h) {
    switch (how) {
        case 2: return CGAffineTransformMake(-1, 0, 0, 1, w, 0);
        case 3: return CGAffineTransformMake(-1, 0, 0, -1, w, h);
        case 4: return CGAffineTransformMake(1, 0, 0, -1, 0, h);
        case 5: return CGAffineTransformMake(0, 1, 1, 0, 0, 0);
        case 6: return CGAffineTransformMake(0, 1, -1, 0, h, 0);
        case 7: return CGAffineTransformMake(0, -1, -1, 0, h, w);
        case 8: return CGAffineTransformMake(0, -1, 1, 0, 0, w);
        default: return CGAffineTransformIdentity;
    }
}

// The turns of src/media/picture.blood, for an area of this size, as the same kind of number.
static int as_orientation(int turn) { return (int[]){ 1, 6, 3, 8, 2, 4 }[turn]; }

static CFStringRef type_for(NSString *end) {
    NSDictionary *all = @{ @"jpg" : @"public.jpeg", @"jpeg" : @"public.jpeg", @"png" : @"public.png", @"heic" : @"public.heic", @"heif" : @"public.heic", @"tif" : @"public.tiff", @"tiff" : @"public.tiff" };
    return (__bridge CFStringRef)all[end];
}

// Drawing a PDF does not tell when the disk is full, so the file is looked at again.
BOOL vein_pdf_whole(NSString *path, size_t pages) {
    CGPDFDocumentRef doc = CGPDFDocumentCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:path]);
    BOOL whole = doc && CGPDFDocumentGetNumberOfPages(doc) == pages;
    CGPDFDocumentRelease(doc);
    return whole;
}

static BOOL write_pdf(CGImageRef image, NSString *path, double quality) {
    // As a JPEG inside the page it stays light. What is see-through is kept as it is.
    CGImageRef light = NULL;
    CGImageAlphaInfo alpha = CGImageGetAlphaInfo(image);
    if (alpha == kCGImageAlphaNoneSkipLast) {
        NSMutableData *data = [NSMutableData data];
        CGImageDestinationRef to = CGImageDestinationCreateWithData((__bridge CFMutableDataRef)data, CFSTR("public.jpeg"), 1, NULL);
        if (to) {
            CGImageDestinationAddImage(to, image, (__bridge CFDictionaryRef)@{ (id)kCGImageDestinationLossyCompressionQuality : @(quality) });
            if (CGImageDestinationFinalize(to)) {
                CGDataProviderRef from = CGDataProviderCreateWithCFData((__bridge CFDataRef)data);
                light = CGImageCreateWithJPEGDataProvider(from, NULL, true, kCGRenderingIntentDefault);
                CGDataProviderRelease(from);
            }
            CFRelease(to);
        }
    }
    CGFloat w = CGImageGetWidth(image), h = CGImageGetHeight(image), fit = MIN(1, 842 / MAX(w, h));
    CGRect page = CGRectMake(0, 0, MAX(1, w * fit), MAX(1, h * fit));
    CGContextRef c = CGPDFContextCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:path], &page, NULL);
    if (c) {
        CGPDFContextBeginPage(c, NULL);
        CGContextDrawImage(c, page, light ?: image);
        CGPDFContextEndPage(c);
        CGPDFContextClose(c);
        CGContextRelease(c);
    }
    CGImageRelease(light);
    return c != NULL && vein_pdf_whole(path, 1);
}

// Keeps what the camera wrote, except what is no longer true.
static NSMutableDictionary *kept_facts(NSDictionary *p) {
    NSMutableDictionary *out = [NSMutableDictionary dictionary];
    for (NSString *key in @[ (id)kCGImagePropertyExifDictionary, (id)kCGImagePropertyExifAuxDictionary, (id)kCGImagePropertyGPSDictionary, (id)kCGImagePropertyTIFFDictionary, (id)kCGImagePropertyIPTCDictionary, (id)kCGImagePropertyDPIWidth, (id)kCGImagePropertyDPIHeight ])
        if (p[key]) out[key] = p[key];
    NSMutableDictionary *exif = [out[(id)kCGImagePropertyExifDictionary] mutableCopy], *tiff = [out[(id)kCGImagePropertyTIFFDictionary] mutableCopy];
    [exif removeObjectsForKeys:@[ (id)kCGImagePropertyExifPixelXDimension, (id)kCGImagePropertyExifPixelYDimension ]];
    [tiff removeObjectForKey:(id)kCGImagePropertyTIFFOrientation];
    if (exif) out[(id)kCGImagePropertyExifDictionary] = exif;
    if (tiff) out[(id)kCGImagePropertyTIFFDictionary] = tiff;
    out[(id)kCGImagePropertyOrientation] = @1;
    return out;
}

int32_t vein_picture_make(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn, const uint8_t *p, size_t pn) {
    @autoreleasepool {
        NSArray<NSString *> *plan = [text_of(p, pn) componentsSeparatedByString:@" "];
        NSString *path = text_of(t, tn), *end = path.pathExtension.lowercaseString;
        if (plan.count != 9 || path.length == 0 || [NSFileManager.defaultManager fileExistsAtPath:path]) return UNWRITABLE;
        double v[9];
        for (int i = 0; i < 9; i++) v[i] = plan[i].doubleValue;
        CGRect area = CGRectMake(v[0], v[1], v[2], v[3]);
        int turn = (int)v[4];
        size_t w = (size_t)v[5], h = (size_t)v[6];
        if (area.size.width < 1 || area.size.height < 1 || w < 1 || h < 1 || turn < 0 || turn > 5 || w > 100000 || h > 100000) return UNWRITABLE;
        BOOL strip = v[8] != 0, pdf = [end isEqualToString:@"pdf"], jpeg = [end hasPrefix:@"jp"];
        if (!pdf && !type_for(end)) return UNWRITABLE;
        CGImageSourceRef source = open_picture(text_of(f, fn));
        CGImageRef image = source ? CGImageSourceCreateImageAtIndex(source, 0, NULL) : NULL;
        NSDictionary *facts = image ? (__bridge_transfer NSDictionary *)CGImageSourceCopyPropertiesAtIndex(source, 0, NULL) : nil;
        if (source) CFRelease(source);
        if (!image) return UNREADABLE;
        CGFloat iw = CGImageGetWidth(image), ih = CGImageGetHeight(image);
        // Stored picture -> upright -> cut -> turned -> the new size, all counted from the top left, then once from the bottom left as drawing wants it.
        CGAffineTransform m = CGAffineTransformMake(1, 0, 0, -1, 0, ih);
        m = CGAffineTransformConcat(m, upright([facts[(id)kCGImagePropertyOrientation] intValue], iw, ih));
        m = CGAffineTransformConcat(m, CGAffineTransformMakeTranslation(-area.origin.x, -area.origin.y));
        m = CGAffineTransformConcat(m, upright(as_orientation(turn), area.size.width, area.size.height));
        BOOL side = turn == 1 || turn == 3;
        CGFloat aw = side ? area.size.height : area.size.width, ah = side ? area.size.width : area.size.height;
        m = CGAffineTransformConcat(m, CGAffineTransformMakeScale(w / aw, h / ah));
        m = CGAffineTransformConcat(m, CGAffineTransformMake(1, 0, 0, -1, 0, h));
        CGImageAlphaInfo has = CGImageGetAlphaInfo(image);
        BOOL clear = !(has == kCGImageAlphaNone || has == kCGImageAlphaNoneSkipLast || has == kCGImageAlphaNoneSkipFirst);
        BOOL solid = !clear || jpeg;
        // Fine colour steps stay where the new file can hold them.
        BOOL deep = CGImageGetBitsPerComponent(image) == 16 && ([end isEqualToString:@"png"] || [end hasPrefix:@"tif"]);
        CGColorSpaceRef own = CGImageGetColorSpace(image);
        // The name of a colour profile can tell which device made it, so a clean picture gets a common one.
        CGColorSpaceRef space = strip ? CGColorSpaceCreateWithName(own && CGColorSpaceIsWideGamutRGB(own) ? kCGColorSpaceDisplayP3 : kCGColorSpaceSRGB)
            : own && CGColorSpaceGetModel(own) == kCGColorSpaceModelRGB && CGColorSpaceSupportsOutput(own) && !CGColorSpaceUsesExtendedRange(own) ? CGColorSpaceRetain(own) : CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGBitmapInfo info = (CGBitmapInfo)(solid ? kCGImageAlphaNoneSkipLast : kCGImageAlphaPremultipliedLast) | (deep ? kCGBitmapByteOrder16Little : 0);
        CGContextRef c = CGBitmapContextCreate(NULL, w, h, deep ? 16 : 8, 0, space, info);
        CGColorSpaceRelease(space);
        if (!c) { CGImageRelease(image); return UNWRITABLE; }
        if (clear && solid) { CGContextSetRGBFillColor(c, 1, 1, 1, 1); CGContextFillRect(c, CGRectMake(0, 0, w, h)); }
        CGContextSetInterpolationQuality(c, w == (size_t)aw && h == (size_t)ah ? kCGInterpolationNone : kCGInterpolationHigh);
        CGContextConcatCTM(c, m);
        CGContextDrawImage(c, CGRectMake(0, 0, iw, ih), image);
        CGImageRelease(image);
        CGImageRef made = CGBitmapContextCreateImage(c);
        CGContextRelease(c);
        if (!made) return UNWRITABLE;
        double quality = MIN(100, MAX(1, v[7])) / 100;
        BOOL ok = NO;
        if (vein_media_stop(2)) { CGImageRelease(made); return STOPPED; }
        if (pdf) ok = write_pdf(made, path, quality);
        else {
            CGImageDestinationRef to = CGImageDestinationCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:path], type_for(end), 1, NULL);
            if (to) {
                NSMutableDictionary *with = strip ? [NSMutableDictionary dictionary] : kept_facts(facts);
                with[(id)kCGImageDestinationLossyCompressionQuality] = @(quality);
                CGImageDestinationAddImage(to, made, (__bridge CFDictionaryRef)with);
                ok = CGImageDestinationFinalize(to);
                CFRelease(to);
            }
        }
        CGImageRelease(made);
        return ok ? DONE : UNWRITABLE;
    }
}

// Files from the internet carry a mark, and the system checks marked programs before they first run. An archive must not wash it off.
int32_t vein_carry_origin(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn) {
    @autoreleasepool {
        const char *mark = "com.apple.quarantine";
        NSString *from = text_of(f, fn), *to = text_of(t, tn);
        if (from.length == 0 || to.length == 0) return 0;
        char value[1024];
        ssize_t size = getxattr(from.fileSystemRepresentation, mark, value, sizeof value, 0, 0);
        // Only "there is none" means that nothing has to be marked.
        if (size < 0) return errno == ENOATTR || errno == ENOTSUP ? 1 : 0;
        if (size == 0) return 1;
        char *roots[] = { (char *)to.fileSystemRepresentation, NULL };
        FTS *tree = fts_open(roots, FTS_PHYSICAL | FTS_NOCHDIR, NULL);
        if (!tree) return 0;
        BOOL ok = YES;
        for (FTSENT *e; (e = fts_read(tree));) {
            if (e->fts_info != FTS_F && e->fts_info != FTS_D) { if (e->fts_info == FTS_ERR || e->fts_info == FTS_DNR || e->fts_info == FTS_NS) ok = NO; continue; }
            if (setxattr(e->fts_accpath, mark, value, (size_t)size, 0, XATTR_NOFOLLOW) == 0) continue;
            // A file that came out read-only refuses the mark until it may be written for a moment.
            mode_t mode = e->fts_statp->st_mode & 07777;
            chmod(e->fts_accpath, mode | 0200);
            if (setxattr(e->fts_accpath, mark, value, (size_t)size, 0, XATTR_NOFOLLOW) != 0) ok = NO;
            chmod(e->fts_accpath, mode);
        }
        fts_close(tree);
        return ok ? 1 : 0;
    }
}

int32_t vein_move_new(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn) {
    @autoreleasepool {
        NSString *from = text_of(f, fn), *to = text_of(t, tn);
        if (from.length == 0 || to.length == 0) return -1;
        const char *a = from.fileSystemRepresentation, *b = to.fileSystemRepresentation;
        if (renamex_np(a, b, RENAME_EXCL) == 0) return 1;
        int why = errno;
        struct stat x, y;
        BOOL there = lstat(b, &y) == 0;
        // Only the capitals change, so the file stands in its own way.
        if (there && lstat(a, &x) == 0 && x.st_ino == y.st_ino && x.st_dev == y.st_dev && [from caseInsensitiveCompare:to] == NSOrderedSame) return rename(a, b) == 0 ? 1 : -1;
        if (there) return 0;
        if (why == EXDEV) return -2;
        // Some disks from other systems do not know this kind of move. A second name for a file is never made over another one.
        if (why == ENOTSUP || why == EINVAL) {
            // Not of what a link leads to.
            if (linkat(AT_FDCWD, a, AT_FDCWD, b, 0) == 0) { if (unlink(a) == 0) return 1; unlink(b); return -1; }
            if (errno == EEXIST) return 0;
            // Folders, and disks without second names. Between the look above and this something could still take the name.
            return rename(a, b) == 0 ? 1 : errno == EXDEV ? -2 : -1;
        }
        return -1;
    }
}

static const uint32_t kLocks = UF_IMMUTABLE | UF_APPEND;

// The rights that the folder was made with say it already.
int32_t vein_own_folder(const uint8_t *s, size_t n, uint32_t hidden) { (void)s; (void)n; (void)hidden; return 1; }

int32_t vein_land_new(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn) {
    @autoreleasepool {
        NSString *from = text_of(f, fn), *to = text_of(t, tn);
        if (from.length == 0 || to.length == 0) return -1;
        const char *a = from.fileSystemRepresentation;
        struct stat st;
        if (lstat(a, &st) != 0) return -1;
        BOOL locked = (st.st_flags & kLocks) != 0, closed = S_ISDIR(st.st_mode) && !(st.st_mode & S_IWUSR);
        if (locked) lchflags(a, st.st_flags & ~kLocks);
        if (closed) chmod(a, (st.st_mode & 07777) | S_IWUSR);
        int32_t answer = vein_move_new(f, fn, t, tn);
        // What it was before, wherever it is now.
        const char *now = answer == 1 ? to.fileSystemRepresentation : a;
        if (closed) chmod(now, st.st_mode & 07777);
        if (locked) lchflags(now, st.st_flags);
        return answer;
    }
}

int32_t vein_loosen(const uint8_t *s, size_t n) {
    @autoreleasepool {
        NSString *path = text_of(s, n);
        if (path.length == 0) return 0;
        char *roots[] = { (char *)path.fileSystemRepresentation, NULL };
        FTS *tree = fts_open(roots, FTS_PHYSICAL | FTS_NOCHDIR, NULL);
        if (!tree) return 0;
        // A folder comes before what is in it, so it can be opened by the time its contents are read.
        for (FTSENT *e; (e = fts_read(tree));) {
            if (e->fts_info == FTS_DP) continue;
            struct stat st;
            if (lstat(e->fts_accpath, &st) != 0) continue;
            if (st.st_flags & kLocks) lchflags(e->fts_accpath, st.st_flags & ~kLocks);
            if (S_ISDIR(st.st_mode) && (st.st_mode & S_IRWXU) != S_IRWXU) {
                BOOL open_now = chmod(e->fts_accpath, (st.st_mode & 07777) | S_IRWXU) == 0;
                // Once more, but only once: a disk can refuse for ever.
                if (e->fts_info == FTS_DNR && open_now && e->fts_number == 0) { e->fts_number = 1; fts_set(tree, e, FTS_AGAIN); }
            }
        }
        fts_close(tree);
        return 1;
    }
}
