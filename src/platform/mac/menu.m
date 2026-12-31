// The menu bar icon, and the system's light or dark look.
#import "vein_mac.h"

@interface VeinMenu : NSObject
@property (nonatomic, strong) NSStatusItem *item;
@end

static uint32_t g_picked;

static NSString *g_pending_url = @"";

@implementation VeinMenu
- (void)open:(id)sender { (void)sender; vein_post(EV_TOGGLE); }
- (void)settings:(id)sender { (void)sender; vein_post(EV_SETTINGS); }
- (void)line:(NSMenuItem *)sender { g_picked = (uint32_t)(sender.tag & 0xFFFFFFF); vein_post(EV_MENU); }
- (void)quit:(id)sender { (void)sender; vein_post(EV_QUIT); }
- (void)look:(NSNotification *)note { (void)note; vein_post(EV_LOOK); }
- (void)handleGetURL:(NSAppleEventDescriptor *)event withReplyEvent:(NSAppleEventDescriptor *)reply {
    (void)reply;
    NSString *url = [[event paramDescriptorForKeyword:keyDirectObject] stringValue];
    if (url.length > 0 && url.length <= 1024) {
        g_pending_url = [url copy];
        vein_post(EV_URL);
    }
}
@end

static VeinMenu *g_menu;

void vein_start(void) {
    if (g_menu) return;
    @autoreleasepool {
        g_menu = [VeinMenu new];
        NSStatusItem *item = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
        NSImage *icon = [NSImage imageWithSystemSymbolName:@"drop.fill" accessibilityDescription:@"Vein"];
        icon = [icon imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:14 weight:NSFontWeightMedium]];
        icon.template = YES;
        item.button.image = icon;
        item.button.toolTip = @"Vein";
        NSMenu *menu = [NSMenu new];
        NSArray *rows = @[ @[ @"Open Vein", @"open:", @"" ], @[ @"Settings…", @"settings:", @"," ], @[ @"Quit Vein", @"quit:", @"q" ] ];
        for (NSArray *row in rows) {
            if ([row[2] isEqual:@"q"]) [menu addItem:NSMenuItem.separatorItem];
            NSMenuItem *line = [[NSMenuItem alloc] initWithTitle:row[0] action:NSSelectorFromString(row[1]) keyEquivalent:row[2]];
            line.target = g_menu;
            [menu addItem:line];
        }
        item.menu = menu;
        g_menu.item = item;
        [NSDistributedNotificationCenter.defaultCenter addObserver:g_menu selector:@selector(look:)
            name:@"AppleInterfaceThemeChangedNotification" object:nil];
        // A timer stands still while the computer sleeps, and knows nothing of a clock that was changed.
        void (^clock)(NSNotification *) = ^(NSNotification *note) { (void)note; vein_post(EV_CLOCK); };
        [NSWorkspace.sharedWorkspace.notificationCenter addObserverForName:NSWorkspaceDidWakeNotification object:nil queue:nil usingBlock:clock];
        [NSNotificationCenter.defaultCenter addObserverForName:NSSystemClockDidChangeNotification object:nil queue:nil usingBlock:clock];
        [NSNotificationCenter.defaultCenter addObserverForName:NSSystemTimeZoneDidChangeNotification object:nil queue:nil usingBlock:clock];
        [NSAppleEventManager.sharedAppleEventManager setEventHandler:g_menu andSelector:@selector(handleGetURL:withReplyEvent:)
            forEventClass:kInternetEventClass andEventID:kAEGetURL];
    }
}

// The system keeps this up to date by itself, so asking costs next to nothing. A test cannot switch VoiceOver on, so it says so by itself.
uint32_t vein_reader_on(void) {
    static int test = -1;
    if (test < 0) test = getenv("VEIN_READER") != NULL;
    return test || NSWorkspace.sharedWorkspace.voiceOverEnabled;
}

// The window tells VoiceOver itself.
int32_t vein_say(const uint8_t *words, size_t n) { (void)words; (void)n; return 0; }

uint32_t vein_is_dark(void) {
    return [[NSUserDefaults.standardUserDefaults stringForKey:@"AppleInterfaceStyle"] isEqual:@"Dark"] ? 1 : 0;
}

// What stands in the menu bar: a picture or a few letters that the user chose, and beside it a short text that Vein shows now.
static NSString *g_icon_letters = @"";
static NSString *g_menu_words = @"";

static void show_in_menu_bar(void) {
    NSStatusBarButton *button = g_menu.item.button;
    BOOL both = g_icon_letters.length > 0 && g_menu_words.length > 0;
    // Digits of one width, so that the icons beside it do not move each minute.
    button.font = [NSFont monospacedDigitSystemFontOfSize:NSFont.systemFontSize weight:NSFontWeightRegular];
    button.imagePosition = g_menu_words.length > 0 || g_icon_letters.length > 0 ? NSImageLeft : NSImageOnly;
    button.title = [NSString stringWithFormat:@"%@%@%@", g_icon_letters, both || (g_menu_words.length > 0 && button.image) ? @" " : @"", g_menu_words];
    // The icon alone keeps its square place.
    g_menu.item.length = g_menu_words.length > 0 || g_icon_letters.length > 0 ? NSVariableStatusItemLength : NSSquareStatusItemLength;
}

int32_t vein_show_icon(uint32_t on) {
    if (!g_menu.item) return 0;
    g_menu.item.visible = on != 0;
    return 1;
}

// At most so many letters as a person counts them. One emoji can be made of many signs.
static NSString *first_letters(NSString *text, NSUInteger most) {
    __block NSUInteger seen = 0, end = 0;
    [text enumerateSubstringsInRange:NSMakeRange(0, text.length) options:NSStringEnumerationByComposedCharacterSequences usingBlock:^(NSString *letter, NSRange at, NSRange around, BOOL *stop) {
        (void)letter; (void)around;
        end = NSMaxRange(at);
        *stop = ++seen == most;
    }];
    return [text substringToIndex:end];
}

int32_t vein_set_menu_icon(const uint8_t *icon, uint64_t len) {
    @autoreleasepool {
        if (!g_menu || !g_menu.item || !g_menu.item.button) return 0;
        NSString *raw = (icon && len > 0 && len <= 64)
            ? [[NSString alloc] initWithBytes:icon length:(NSUInteger)len encoding:NSUTF8StringEncoding] : @"";
        raw = [raw stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        NSString *symName = raw.length == 0 ? @"drop.fill" : raw;
        NSImage *img = [NSImage imageWithSystemSymbolName:symName accessibilityDescription:@"Vein"];
        img = [img imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:14 weight:NSFontWeightMedium]];
        img.template = YES;
        g_menu.item.button.image = img;
        g_icon_letters = img ? @"" : raw.length > 0 ? first_letters(raw, 4) : @"💧";
        show_in_menu_bar();
        return 1;
    }
}

int32_t vein_set_menu_text(const uint8_t *text, uint64_t len) {
    @autoreleasepool {
        if (!g_menu.item.button) return 0;
        NSString *said = (text && len > 0 && len <= 300) ? [[NSString alloc] initWithBytes:text length:(NSUInteger)len encoding:NSUTF8StringEncoding] : nil;
        g_menu_words = said ?: @"";
        show_in_menu_bar();
        return 1;
    }
}

// Marks the lines that belong to extensions, so that they can be taken out again.
#define OWN_LINE (1 << 28)

int32_t vein_set_menu_lines(const uint8_t *text, uint64_t len, uint32_t gen) {
    @autoreleasepool {
        NSMenu *menu = g_menu.item.menu;
        if (!menu || len > 65536) return 0;
        for (NSInteger i = menu.numberOfItems - 1; i >= 0; i--) if ([menu itemAtIndex:i].tag & OWN_LINE) [menu removeItemAtIndex:i];
        if (!text || len == 0) return 1;
        NSString *all = [[NSString alloc] initWithBytes:text length:(NSUInteger)len encoding:NSUTF8StringEncoding];
        if (!all) return 0;
        // Off by itself, a line with an action would come back on.
        menu.autoenablesItems = NO;
        NSInteger place = 0, at = 0;
        for (NSString *row in [all componentsSeparatedByString:@"\n"]) {
            NSArray<NSString *> *parts = [row componentsSeparatedByString:@"\t"];
            if (parts.count != 2 || at > 255) { at++; continue; }
            NSMenuItem *line;
            if ([parts[0] isEqual:@"h"]) line = [NSMenuItem sectionHeaderWithTitle:parts[1]];
            else line = [[NSMenuItem alloc] initWithTitle:parts[1] action:[parts[0] isEqual:@"i"] ? @selector(line:) : nil keyEquivalent:@""];
            line.target = g_menu;
            line.enabled = [parts[0] isEqual:@"i"];
            line.tag = OWN_LINE | (NSInteger)((gen & 4095) << 8) | at++;
            [menu insertItem:line atIndex:place++];
        }
        NSMenuItem *rule = NSMenuItem.separatorItem;
        rule.tag = OWN_LINE;
        [menu insertItem:rule atIndex:place];
        return 1;
    }
}

uint32_t vein_menu_picked(void) { return g_picked; }

uint64_t vein_open_url_get(uint8_t *out, uint64_t cap) {
    @autoreleasepool {
        if (g_pending_url.length == 0) return 0;
        NSData *d = [g_pending_url dataUsingEncoding:NSUTF8StringEncoding];
        if (!d) return 0;
        uint64_t n = (uint64_t)d.length;
        if (out && cap > 0) {
            memcpy(out, d.bytes, (size_t)(n < cap ? n : cap));
            g_pending_url = @"";
        }
        return n;
    }
}
