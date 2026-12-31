// Dragging something out of Vein's window. Blood asks AppKit for each event itself, and the drag runs inside that question until it is dropped.
#import "vein_mac.h"

enum { BEGAN = 1, FAILED = 0 };
enum { FILES = 1, TEXT = 2 };
static const NSUInteger FILES_MAX = 1000, SHOWN_MAX = 200;
static const size_t DATA_MAX = 4 << 20;
static const CGFloat ICON = 48;

@interface VeinDrag : NSObject <NSDraggingSource>
@property (nonatomic, weak) NSWindow *window;
@end

static VeinDrag *g_drag;

@implementation VeinDrag
// Only a copy, so that nobody moves or deletes what was dragged.
- (NSDragOperation)draggingSession:(NSDraggingSession *)session sourceOperationMaskForDraggingContext:(NSDraggingContext)context {
    (void)session; (void)context;
    return NSDragOperationCopy;
}
- (BOOL)ignoreModifierKeysForDraggingSession:(NSDraggingSession *)session { (void)session; return YES; }

- (void)draggingSession:(NSDraggingSession *)session endedAtPoint:(NSPoint)point operation:(NSDragOperation)operation {
    (void)session; (void)point; (void)operation;
    if (g_drag == self) g_drag = nil;
    // The system kept the release of the button for itself, and Blood would think that it is still held. It is told far outside, where it is no click on anything.
    NSWindow *window = self.window;
    if (!window) return;
    NSEvent *up = [NSEvent mouseEventWithType:NSEventTypeLeftMouseUp location:NSMakePoint(-10000, -10000) modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime
        windowNumber:window.windowNumber context:nil eventNumber:0 clickCount:1 pressure:0];
    if (up) [NSApp postEvent:up atStart:NO];
}
@end

// Vein's window under the pointer. A quick hand can have left it already.
static NSWindow *window_dragged(void) {
    NSInteger number = [NSWindow windowNumberAtPoint:NSEvent.mouseLocation belowWindowWithWindowNumber:0];
    NSWindow *window = [NSApp windowWithWindowNumber:number] ?: NSApp.currentEvent.window ?: NSApp.keyWindow ?: panel_window();
    return window.isVisible ? window : nil;
}

static NSArray<NSURL *> *files_in(NSString *lines) {
    NSMutableArray<NSURL *> *files = [NSMutableArray array];
    for (NSString *path in [lines componentsSeparatedByString:@"\n"]) {
        if (files.count >= FILES_MAX) break;
        if (path.isAbsolutePath && [NSFileManager.defaultManager attributesOfItemAtPath:path error:nil]) [files addObject:[NSURL fileURLWithPath:path]];
    }
    return files;
}

static NSImage *picture_of(NSString *text) {
    NSString *shown = [[text componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet] componentsJoinedByString:@" "];
    if (shown.length > SHOWN_MAX) shown = [shown substringWithRange:[shown rangeOfComposedCharacterSequencesForRange:NSMakeRange(0, SHOWN_MAX)]];
    NSMutableParagraphStyle *line = [NSMutableParagraphStyle new];
    line.lineBreakMode = NSLineBreakByTruncatingTail;
    NSDictionary *look = @{ NSFontAttributeName : [NSFont systemFontOfSize:13], NSForegroundColorAttributeName : NSColor.labelColor, NSParagraphStyleAttributeName : line };
    NSSize size = [shown sizeWithAttributes:look];
    size = NSMakeSize(MIN(ceil(size.width), 280) + 16, ceil(size.height) + 10);
    return [NSImage imageWithSize:size flipped:NO drawingHandler:^BOOL(NSRect all) {
        [[NSColor.windowBackgroundColor colorWithAlphaComponent:0.9] setFill];
        [[NSBezierPath bezierPathWithRoundedRect:all xRadius:6 yRadius:6] fill];
        [shown drawInRect:NSInsetRect(all, 8, 5) withAttributes:look];
        return YES;
    }];
}

static NSDraggingItem *item_for(id<NSPasteboardWriting> what, NSImage *picture, NSSize size, NSPoint at) {
    NSDraggingItem *item = [[NSDraggingItem alloc] initWithPasteboardWriter:what];
    [item setDraggingFrame:NSMakeRect(at.x - size.width / 2, at.y - size.height / 2, size.width, size.height) contents:picture];
    return item;
}

int32_t vein_drag_out(uint32_t kind, const uint8_t *data, size_t n) {
    @autoreleasepool {
        if (!NSThread.isMainThread || !NSApp || !data || n == 0 || n > DATA_MAX || (kind != FILES && kind != TEXT) || g_drag) return FAILED;
        // Without a held button there would be nothing to end it.
        if (!(NSEvent.pressedMouseButtons & 1)) return FAILED;
        NSString *text = [[NSString alloc] initWithBytes:data length:n encoding:NSUTF8StringEncoding];
        NSWindow *window = window_dragged();
        NSView *view = window.contentView;
        if (text.length == 0 || !view) return FAILED;
        NSPoint place = window.mouseLocationOutsideOfEventStream, at = [view convertPoint:place fromView:nil];
        NSMutableArray<NSDraggingItem *> *items = [NSMutableArray array];
        if (kind == FILES) {
            for (NSURL *file in files_in(text)) [items addObject:item_for(file, [NSWorkspace.sharedWorkspace iconForFile:file.path], NSMakeSize(ICON, ICON), at)];
        } else {
            NSImage *picture = picture_of(text);
            NSPasteboardItem *words = [NSPasteboardItem new];
            if ([words setString:text forType:NSPasteboardTypeString]) [items addObject:item_for(words, picture, picture.size, at)];
        }
        if (items.count == 0) return FAILED;
        NSEvent *event = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDragged location:place modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime
            windowNumber:window.windowNumber context:nil eventNumber:0 clickCount:1 pressure:1];
        g_drag = [VeinDrag new];
        g_drag.window = window;
        NSDraggingSession *session = nil;
        // AppKit answers with an exception to a window that goes away at this moment.
        @try { session = [view beginDraggingSessionWithItems:items event:event source:g_drag]; } @catch (NSException *odd) { (void)odd; }
        if (!session) { g_drag = nil; return FAILED; }
        session.animatesToStartingPositionsOnCancelOrFail = YES;
        if (items.count > 1) session.draggingFormation = NSDraggingFormationPile;
        return BEGAN;
    }
}
