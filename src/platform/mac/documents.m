// PDFs, the words in them and in pictures, and drawing rich text onto pages. The frameworks for it are loaded when they are first
// needed, so that a Vein that only waits does not carry them.
#import "vein_mac.h"
#import <PDFKit/PDFKit.h>
#import <Vision/Vision.h>
#include <dlfcn.h>

enum { DONE = 1, NOTHING = 2, UNREADABLE = 0, UNWRITABLE = -1, STOPPED = -3, LOCKED = -4 };

static NSString *text_of(const uint8_t *s, size_t n) { return [[NSString alloc] initWithBytes:s length:n encoding:NSUTF8StringEncoding]; }

static void *framework(const char *name) {
    char path[256];
    snprintf(path, sizeof path, "/System/Library/Frameworks/%s.framework/%s", name, name);
    return dlopen(path, RTLD_LAZY);
}

static NSString *constant(void *library, const char *name) {
    void *at = library ? dlsym(library, name) : NULL;
    return at ? *(NSString *const __unsafe_unretained *)at : nil;
}

static PDFDocument *open_pdf(NSString *path) {
    framework("PDFKit");
    return path.length ? [[NSClassFromString(@"PDFDocument") alloc] initWithURL:[NSURL fileURLWithPath:path]] : nil;
}

// Some files are locked with an empty password, which only limits what others may do with them.
static BOOL shut(PDFDocument *doc) { return doc.isLocked && ![doc unlockWithPassword:@""]; }

int32_t vein_pdf_pages(const uint8_t *s, size_t n) {
    @autoreleasepool {
        PDFDocument *doc = open_pdf(text_of(s, n));
        if (!doc) return UNREADABLE;
        return shut(doc) ? LOCKED : (int32_t)MIN(doc.pageCount, 1000000u);
    }
}

int32_t vein_pdf_make(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn, const uint8_t *p, size_t pn) {
    @autoreleasepool {
        void *kit = framework("PDFKit");
        NSArray<NSString *> *from = [text_of(f, fn) componentsSeparatedByString:@"\n"], *plan = [text_of(p, pn) componentsSeparatedByString:@" "];
        NSString *to = text_of(t, tn);
        if (to.length == 0 || [NSFileManager.defaultManager fileExistsAtPath:to]) return UNWRITABLE;
        if ([plan[0] isEqualToString:@"small"]) {
            PDFDocument *doc = open_pdf(from[0]);
            if (!doc) return UNREADABLE;
            if (shut(doc)) return LOCKED;
            NSMutableDictionary *how = [NSMutableDictionary dictionary];
            for (NSString *key in @[ constant(kit, "PDFDocumentSaveImagesAsJPEGOption") ?: @"", constant(kit, "PDFDocumentOptimizeImagesForScreenOption") ?: @"" ])
                if (key.length) how[key] = @YES;
            return [doc writeToFile:to withOptions:how] && vein_pdf_whole(to, doc.pageCount) ? DONE : UNWRITABLE;
        }
        PDFDocument *made = [[NSClassFromString(@"PDFDocument") alloc] init];
        // The pages belong to their documents, so these stay until the new one is written.
        NSMutableArray *open = [NSMutableArray array];
        for (NSString *path in from) {
            PDFDocument *doc = open_pdf(path);
            if (!doc) return UNREADABLE;
            if (shut(doc)) return LOCKED;
            [open addObject:doc];
            if ([plan[0] isEqualToString:@"merge"]) {
                for (NSUInteger i = 0; i < doc.pageCount; i++) {
                    if (vein_media_stop(2)) return STOPPED;
                    PDFPage *page = [[doc pageAtIndex:i] copy];
                    if (!page) return UNREADABLE;
                    [made insertPage:page atIndex:made.pageCount];
                }
            } else for (NSUInteger k = 1; k < plan.count; k++) {
                if (vein_media_stop(2)) return STOPPED;
                NSUInteger i = (NSUInteger)plan[k].longLongValue;
                PDFPage *page = i < doc.pageCount ? [[doc pageAtIndex:i] copy] : nil;
                if (!page) return UNREADABLE;
                [made insertPage:page atIndex:made.pageCount];
            }
        }
        if (made.pageCount == 0) return NOTHING;
        return [made writeToFile:to] && vein_pdf_whole(to, made.pageCount) ? DONE : UNWRITABLE;
    }
}

static NSString *see_words(VNImageRequestHandler *handler) {
    VNRecognizeTextRequest *look = [[NSClassFromString(@"VNRecognizeTextRequest") alloc] init];
    look.recognitionLevel = VNRequestTextRecognitionLevelAccurate;
    look.usesLanguageCorrection = YES;
    if (@available(macOS 13.0, *)) look.automaticallyDetectsLanguage = YES;
    look.preferBackgroundProcessing = qos_class_self() <= QOS_CLASS_UTILITY;
    if (![handler performRequests:@[ look ] error:NULL]) return nil;
    NSMutableArray *lines = [NSMutableArray array];
    for (VNRecognizedTextObservation *found in look.results) {
        NSString *best = [found topCandidates:1].firstObject.string;
        if (best.length) [lines addObject:best];
    }
    return [lines componentsJoinedByString:@"\n"];
}

static CGImageRef draw_page(PDFPage *page) CF_RETURNS_RETAINED {
    CGRect box = [page boundsForBox:kPDFDisplayBoxCropBox];
    if (page.rotation % 180 != 0) box.size = CGSizeMake(box.size.height, box.size.width);
    // About 200 dots for each inch, which is enough to read small print.
    CGFloat scale = MIN(200.0 / 72.0, 5000 / MAX(1, MAX(box.size.width, box.size.height)));
    size_t w = (size_t)(box.size.width * scale), h = (size_t)(box.size.height * scale);
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = w && h ? CGBitmapContextCreate(NULL, w, h, 8, 0, space, (CGBitmapInfo)kCGImageAlphaNoneSkipLast) : NULL;
    CGColorSpaceRelease(space);
    if (!c) return NULL;
    CGContextSetRGBFillColor(c, 1, 1, 1, 1);
    CGContextFillRect(c, CGRectMake(0, 0, w, h));
    CGContextScaleCTM(c, scale, scale);
    [page drawWithBox:kPDFDisplayBoxCropBox toContext:c];
    CGImageRef image = CGBitmapContextCreateImage(c);
    CGContextRelease(c);
    return image;
}

int32_t vein_words_make(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn) {
    @autoreleasepool {
        NSString *from = text_of(f, fn), *to = text_of(t, tn), *all = nil;
        if (to.length == 0 || [NSFileManager.defaultManager fileExistsAtPath:to]) return UNWRITABLE;
        framework("Vision");
        Class viewer = NSClassFromString(@"VNImageRequestHandler");
        NSCharacterSet *blank = NSCharacterSet.whitespaceAndNewlineCharacterSet;
        if ([from.pathExtension.lowercaseString isEqualToString:@"pdf"]) {
            PDFDocument *doc = open_pdf(from);
            if (!doc) return UNREADABLE;
            if (shut(doc)) return LOCKED;
            NSMutableArray *pages = [NSMutableArray array];
            NSUInteger with_words = 0, failed = 0;
            for (NSUInteger i = 0; i < doc.pageCount; i++) {
                if (vein_media_stop(2)) return STOPPED;
                @autoreleasepool {
                    PDFPage *page = [doc pageAtIndex:i];
                    NSString *text = [page.string stringByTrimmingCharactersInSet:blank];
                    if (text.length == 0) {
                        CGImageRef image = draw_page(page);
                        NSString *seen = image ? see_words([[viewer alloc] initWithCGImage:image options:@{}]) : nil;
                        if (image) CGImageRelease(image);
                        // Said in its place, so that nobody takes the text for the whole document.
                        if (!seen) { [pages addObject:[NSString stringWithFormat:@"[Page %lu could not be read]", (unsigned long)i + 1]]; failed++; continue; }
                        text = [seen stringByTrimmingCharactersInSet:blank];
                    }
                    if (text.length) { [pages addObject:text]; with_words++; }
                }
            }
            if (with_words == 0 && failed > 0) return UNREADABLE;
            all = with_words ? [pages componentsJoinedByString:@"\n\n"] : @"";
        } else {
            CGImageSourceRef source = CGImageSourceCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:from ?: @""], NULL);
            // Upright, and not larger than reading needs.
            NSDictionary *how = @{ (id)kCGImageSourceCreateThumbnailFromImageAlways : @YES, (id)kCGImageSourceCreateThumbnailWithTransform : @YES, (id)kCGImageSourceThumbnailMaxPixelSize : @6000 };
            CGImageRef image = source ? CGImageSourceCreateThumbnailAtIndex(source, 0, (__bridge CFDictionaryRef)how) : NULL;
            if (source) CFRelease(source);
            if (!image) return UNREADABLE;
            all = see_words([[viewer alloc] initWithCGImage:image options:@{}]);
            CGImageRelease(image);
            if (!all) return UNREADABLE;
        }
        if (vein_media_stop(2)) return STOPPED;
        if ([all stringByTrimmingCharactersInSet:blank].length == 0) return NOTHING;
        return [[all stringByAppendingString:@"\n"] writeToFile:to atomically:NO encoding:NSUTF8StringEncoding error:NULL] ? DONE : UNWRITABLE;
    }
}

int32_t vein_document_make(const uint8_t *f, size_t fn, const uint8_t *t, size_t tn) {
    @autoreleasepool {
        NSString *from = text_of(f, fn), *to = text_of(t, tn);
        if (from.length == 0 || to.length == 0 || [NSFileManager.defaultManager fileExistsAtPath:to]) return UNWRITABLE;
        NSTextStorage *text = [[NSTextStorage alloc] initWithURL:[NSURL fileURLWithPath:from] options:@{ NSDocumentTypeDocumentOption : NSRTFTextDocumentType } documentAttributes:NULL error:NULL];
        if (!text) return UNREADABLE;
        if (text.length == 0) return NOTHING;
        CGRect page = CGRectMake(0, 0, 595, 842);
        if (![[NSLocale.currentLocale objectForKey:NSLocaleUsesMetricSystem] boolValue]) page.size = CGSizeMake(612, 792);
        const CGFloat edge = 60;
        CGSize room = CGSizeMake(page.size.width - edge * 2, page.size.height - edge * 2);
        NSLayoutManager *layout = [[NSLayoutManager alloc] init];
        [text addLayoutManager:layout];
        CGContextRef c = CGPDFContextCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:to], &page, NULL);
        if (!c) return UNWRITABLE;
        NSGraphicsContext *before = NSGraphicsContext.currentContext;
        NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:c flipped:YES];
        NSUInteger done = 0;
        size_t pages = 0;
        int32_t answer = DONE;
        while (done < layout.numberOfGlyphs) {
            if (vein_media_stop(2)) { answer = STOPPED; break; }
            NSTextContainer *sheet = [[NSTextContainer alloc] initWithSize:room];
            sheet.lineFragmentPadding = 0;
            [layout addTextContainer:sheet];
            NSRange here = [layout glyphRangeForTextContainer:sheet];
            // Something too large for a page would go on for ever.
            if (here.length == 0) { answer = UNWRITABLE; break; }
            CGPDFContextBeginPage(c, NULL);
            CGContextTranslateCTM(c, 0, page.size.height);
            CGContextScaleCTM(c, 1, -1);
            [layout drawBackgroundForGlyphRange:here atPoint:CGPointMake(edge, edge)];
            [layout drawGlyphsForGlyphRange:here atPoint:CGPointMake(edge, edge)];
            CGPDFContextEndPage(c);
            pages++;
            done = NSMaxRange(here);
        }
        NSGraphicsContext.currentContext = before;
        CGPDFContextClose(c);
        CGContextRelease(c);
        return answer == DONE && !vein_pdf_whole(to, pages) ? UNWRITABLE : answer;
    }
}
