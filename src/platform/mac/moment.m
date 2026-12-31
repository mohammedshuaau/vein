// The app in front, and what it shows, read through Accessibility only when a command needs it. Lines are a kind and its values with tabs between.
#import "vein_mac.h"

enum { M_APP = 1, M_WINDOW = 2, M_FILES = 4, M_TEXT = 8, M_TABS = 16 };

// An app that hangs must not hold Vein, and a page can have a hundred thousand elements.
static const float M_PATIENCE = 1.0f;
// All of one read together.
static const double M_READ = 4.0;
static const int M_ELEMENTS = 6000, M_DEPTH = 24;
static const NSUInteger M_FILES_MAX = 1000, M_TEXT_MAX = 60000, M_TABS_MAX = 500;

// Each thread reads by itself. `t_late` stays set until its next read.
static _Thread_local double t_until;
static _Thread_local bool t_late;

// What a question to another app led to. One that waited in vain is not the same as "there is none", so nothing after it is trusted.
static AXError heard(AXError said, double since) {
    if (said == kAXErrorCannotComplete && NSProcessInfo.processInfo.systemUptime - since > M_PATIENCE * 0.8) t_late = true;
    return said;
}

static void begin_read(void) { t_until = NSProcessInfo.processInfo.systemUptime + M_READ; t_late = false; }

static id part_of(id element, NSString *name) {
    CFTypeRef value = NULL;
    if (!t_late && (NSProcessInfo.processInfo.systemUptime > t_until || vein_media_stop(2))) t_late = true;
    if (!element || t_late) return nil;
    // The system counts this for one element only, and waits several seconds for all others.
    AXUIElementSetMessagingTimeout((__bridge AXUIElementRef)element, M_PATIENCE);
    double since = NSProcessInfo.processInfo.systemUptime;
    if (heard(AXUIElementCopyAttributeValue((__bridge AXUIElementRef)element, (__bridge CFStringRef)name, &value), since) != kAXErrorSuccess) return nil;
    return CFBridgingRelease(value);
}

static NSArray *list_of(id element, NSString *name) {
    id value = part_of(element, name);
    return [value isKindOfClass:NSArray.class] ? value : @[];
}

static NSString *words_of(id element, NSString *name) {
    id value = part_of(element, name);
    if ([value isKindOfClass:NSURL.class]) return [(NSURL *)value absoluteString];
    return [value isKindOfClass:NSString.class] ? value : @"";
}

// One line, whatever is in it.
static NSString *escaped(NSString *text) {
    NSMutableString *out = [text mutableCopy];
    for (NSArray<NSString *> *pair in @[@[@"\\", @"\\\\"], @[@"\r\n", @"\\n"], @[@"\n", @"\\n"], @[@"\r", @"\\n"], @[@"\u2028", @"\\n"], @[@"\u2029", @"\\n"], @[@"\t", @"\\t"]])
        [out replaceOccurrencesOfString:pair[0] withString:pair[1] options:0 range:NSMakeRange(0, out.length)];
    return out;
}

static NSRunningApplication *app_with(uint64_t ref) {
    if (ref == 0) return NSWorkspace.sharedWorkspace.frontmostApplication;
    return ref > INT32_MAX ? nil : [NSRunningApplication runningApplicationWithProcessIdentifier:(pid_t)ref];
}

// The file manager names files by number, so the path is looked up.
static NSString *file_at(id element) {
    id value = part_of(element, @"AXURL");
    if (![value isKindOfClass:NSURL.class] || ![(NSURL *)value isFileURL]) return nil;
    return [(NSURL *)value filePathURL].path;
}

static NSString *file_in(id element, int depth, int *left) {
    if (depth > 6 || (*left)-- <= 0) return nil;
    NSString *own = file_at(element);
    if (own) return own;
    for (id child in list_of(element, @"AXChildren")) { NSString *found = file_in(child, depth + 1, left); if (found) return found; }
    return nil;
}

// Lists of files. Columns are lists side by side, so the last one with something selected counts.
static void find_files(id element, int depth, int *left, NSMutableArray<NSString *> *chosen, NSUInteger *count, NSString **folder) {
    if (depth > M_DEPTH || (*left)-- <= 0) return;
    NSString *role = words_of(element, @"AXRole");
    if ([role isEqualToString:@"AXToolbar"] || [role isEqualToString:@"AXMenuBar"]) return;
    BOOL lists = [role isEqualToString:@"AXList"] || [role isEqualToString:@"AXOutline"] || [role isEqualToString:@"AXTable"];
    NSArray *children = list_of(element, @"AXChildren");
    if (lists) {
        NSString *first = nil;
        int tries = 0;
        // Headings and empty rows can come before the first file.
        for (id child in children) { if (first || ++tries > 12) break; first = file_in(child, 0, left); }
        if (first) {
            NSArray *picked = list_of(element, [role isEqualToString:@"AXList"] ? @"AXSelectedChildren" : @"AXSelectedRows");
            if (picked.count > 0) { [chosen removeAllObjects]; *count = 0; }
            for (id one in picked) {
                NSString *path = file_in(one, 0, left);
                // Counted also when it cannot be read, so that nobody takes a part for the whole.
                if (!path || ![chosen containsObject:path]) *count += 1;
                if (path && chosen.count < M_FILES_MAX && ![chosen containsObject:path]) [chosen addObject:path];
            }
            // Below an open folder in a list, files are deeper than the folder that shows.
            *folder = first.stringByDeletingLastPathComponent;
            return;
        }
    }
    for (id child in children) find_files(child, depth + 1, left, chosen, count, folder);
}

static BOOL is_tab(id element) {
    return [words_of(element, @"AXSubrole") isEqualToString:@"AXTabButton"] || [words_of(element, @"AXRole") isEqualToString:@"AXTab"];
}

static NSString *tab_title(id tab) {
    NSString *title = words_of(tab, @"AXTitle");
    if (title.length == 0) title = words_of(tab, @"AXDescription");
    return title;
}

// Tabs are looked for around a page, never inside it, because a page can draw tabs of its own.
static void find_tabs(id element, int depth, int *left, NSMutableArray *tabs) {
    if (depth > M_DEPTH || (*left)-- <= 0 || tabs.count >= M_TABS_MAX) return;
    if ([words_of(element, @"AXRole") isEqualToString:@"AXWebArea"]) return;
    if (is_tab(element)) { if (tab_title(element).length > 0) [tabs addObject:element]; return; }
    for (id child in list_of(element, @"AXChildren")) find_tabs(child, depth + 1, left, tabs);
}

// The page in a window. Without an address it is a part of the browser itself.
static id page_in(id element, int depth, int *left) {
    if (depth > M_DEPTH || (*left)-- <= 0) return nil;
    if ([words_of(element, @"AXRole") isEqualToString:@"AXWebArea"]) return words_of(element, @"AXURL").length > 0 ? element : nil;
    for (id child in list_of(element, @"AXChildren")) { id found = page_in(child, depth + 1, left); if (found) return found; }
    return nil;
}

// Pages, and mails that are written like pages, mark what is selected and say its words only when asked for that mark.
static NSString *marked_text(id element) {
    id mark = part_of(element, @"AXSelectedTextMarkerRange");
    CFTypeRef value = NULL;
    if (!mark || t_late) return @"";
    double since = NSProcessInfo.processInfo.systemUptime;
    if (heard(AXUIElementCopyParameterizedAttributeValue((__bridge AXUIElementRef)element, CFSTR("AXStringForTextMarkerRange"), (__bridge CFTypeRef)mark, &value), since) != kAXErrorSuccess) return @"";
    id text = CFBridgingRelease(value);
    return [text isKindOfClass:NSString.class] ? text : @"";
}

static NSString *selected_text(id root, id window) {
    id used = part_of(root, @"AXFocusedUIElement");
    // What is typed into a field for passwords is never read, whatever the app would tell.
    CFTypeRef kind = NULL;
    if (used) AXUIElementSetMessagingTimeout((__bridge AXUIElementRef)used, M_PATIENCE);
    double since = NSProcessInfo.processInfo.systemUptime;
    if (since > t_until) t_late = true;
    if (t_late) return @"";
    AXError told = used ? heard(AXUIElementCopyAttributeValue((__bridge AXUIElementRef)used, kAXSubroleAttribute, &kind), since) : kAXErrorNoValue;
    NSString *subrole = CFBridgingRelease(kind);
    // Without a clear answer it could be one.
    if (told != kAXErrorSuccess && told != kAXErrorNoValue && told != kAXErrorAttributeUnsupported) return @"";
    if ([subrole isEqual:@"AXSecureTextField"]) return @"";
    NSString *text = words_of(used, @"AXSelectedText");
    if (text.length == 0) text = marked_text(used);
    int left = M_ELEMENTS;
    if (text.length == 0 && window) text = marked_text(page_in(window, 0, &left));
    // A page shows a password as dots, which say how long it is.
    return [text stringByTrimmingCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@"•"]].length > 0 ? text : @"";
}

// Chrome and its relatives keep the text of a page to themselves until a screen reader asks for it, because telling it costs them time.
static BOOL waits_for_a_reader(NSRunningApplication *app) {
    for (NSString *one in @[@"com.google.Chrome", @"org.chromium.Chromium", @"com.microsoft.edgemac", @"com.brave.Browser", @"com.vivaldi.Vivaldi", @"com.operasoftware.Opera", @"company.thebrowser.Browser"])
        if ([app.bundleIdentifier hasPrefix:one]) return YES;
    return NO;
}

// Switches that help on for as long as it takes to read what is selected, and off again. One that was on already belongs to somebody else and stays.
static NSString *text_with_help(id root, id window) {
    static const double WAIT = 7.0, SETTLED = 0.6;
    CFStringRef help = CFSTR("AXEnhancedUserInterface");
    id on = part_of(root, (__bridge NSString *)help);
    // VoiceOver is the one it is meant for.
    if (t_late || vein_reader_on() || ([on respondsToSelector:@selector(boolValue)] && [on boolValue])) return @"";
    AXUIElementRef app = (__bridge AXUIElementRef)root;
    // What it answers says nothing: Chrome says that it cannot do this, and does it, and one that is busy does it later. So it is always taken back below.
    AXUIElementSetAttributeValue(app, help, kCFBooleanTrue);
    double began = NSProcessInfo.processInfo.systemUptime, seen = 0;
    NSString *text = @"";
    while (text.length == 0 && !vein_media_stop(2)) {
        usleep(100000);
        double now = NSProcessInfo.processInfo.systemUptime;
        begin_read();
        int left = M_ELEMENTS;
        if (seen == 0 && window && page_in(window, 0, &left)) seen = now;
        text = selected_text(root, window);
        // Once the page is there, it says soon whether something is selected.
        if (now - began > WAIT || (seen > 0 && now - seen > SETTLED)) break;
    }
    AXUIElementSetAttributeValue(app, help, kCFBooleanFalse);
    return text;
}

static id front_window(id app) {
    id window = part_of(app, @"AXFocusedWindow");
    return window ?: part_of(app, @"AXMainWindow");
}

// The folder that shows. Results of a search come from many folders, and their list has another name.
static NSString *folder_shown(NSString *title, NSString *folder, NSArray<NSString *> *chosen) {
    if (!folder || !title) return folder;
    // In columns a chosen folder is the one whose contents show.
    for (NSString *path in chosen.count == 1 ? @[folder, chosen[0]] : @[folder]) {
        NSString *shown = [NSFileManager.defaultManager displayNameAtPath:path];
        if ([title isEqualToString:shown] || [title isEqualToString:path.lastPathComponent] || [title isEqualToString:path]) return path;
    }
    return nil;
}

static uint64_t hand_over(NSArray<NSString *> *lines, uint8_t *out, uint64_t cap) {
    NSData *all = [[lines componentsJoinedByString:@"\n"] dataUsingEncoding:NSUTF8StringEncoding];
    if (out && cap >= all.length && all.length > 0) memcpy(out, all.bytes, all.length);
    return all.length;
}

uint64_t vein_moment(uint64_t ref, uint32_t parts, uint8_t *out, uint64_t cap) {
    @autoreleasepool {
        NSRunningApplication *app = app_with(ref);
        if (!app || app.processIdentifier == getpid()) return 0;
        NSMutableArray<NSString *> *lines = [NSMutableArray array];
        if (parts & M_APP) [lines addObject:[NSString stringWithFormat:@"app\t%@\t%@\t%@\t%@\t%d", escaped(app.localizedName ?: @""), escaped(app.bundleIdentifier ?: @""),
            escaped(app.bundleURL.path ?: @""), escaped(app.executableURL.path ?: @""), app.processIdentifier]];
        if ((parts & ~(uint32_t)M_APP) == 0) return hand_over(lines, out, cap);
        if (!AXIsProcessTrusted()) { [lines addObject:@"denied"]; return hand_over(lines, out, cap); }
        begin_read();
        id root = CFBridgingRelease(AXUIElementCreateApplication(app.processIdentifier));
        id window = front_window(root);
        if (parts & M_WINDOW) {
            NSString *document = words_of(window, @"AXDocument");
            int left = M_ELEMENTS;
            if (document.length == 0 && window) document = words_of(page_in(window, 0, &left), @"AXURL");
            NSURL *url = [document hasPrefix:@"file:"] ? [NSURL URLWithString:document] : nil;
            [lines addObject:[@"title\t" stringByAppendingString:escaped(words_of(window, @"AXTitle"))]];
            [lines addObject:[@"doc\t" stringByAppendingString:escaped(url.isFileURL ? (url.path ?: @"") : document)]];
        }
        if (parts & M_FILES) {
            NSMutableArray<NSString *> *chosen = [NSMutableArray array];
            NSString *folder = nil;
            int left = M_ELEMENTS;
            NSUInteger count = 0;
            // Without a window in use it is the desktop. Another window that is open must not count then.
            id used = part_of(root, @"AXFocusedWindow");
            if (used) { find_files(used, 0, &left, chosen, &count, &folder); folder = folder_shown(words_of(used, @"AXTitle"), folder, chosen); }
            else for (id child in list_of(root, @"AXChildren")) if ([words_of(child, @"AXRole") isEqualToString:@"AXScrollArea"]) find_files(child, 0, &left, chosen, &count, &folder);
            [lines addObject:[NSString stringWithFormat:@"count\t%lu", (unsigned long)count]];
            if (folder) [lines addObject:[@"folder\t" stringByAppendingString:escaped(folder)]];
            for (NSString *path in chosen) [lines addObject:[@"file\t" stringByAppendingString:escaped(path)]];
        }
        if (parts & M_TEXT) {
            NSString *text = selected_text(root, window);
            if (text.length == 0 && !t_late && waits_for_a_reader(app)) text = text_with_help(root, window);
            if (text.length > M_TEXT_MAX) text = [text substringWithRange:[text rangeOfComposedCharacterSequencesForRange:NSMakeRange(0, M_TEXT_MAX)]];
            if (text.length > 0) [lines addObject:[@"text\t" stringByAppendingString:escaped(text)]];
        }
        if (parts & M_TABS) {
            NSMutableArray *tabs = [NSMutableArray array];
            int left = M_ELEMENTS;
            if (window) find_tabs(window, 0, &left, tabs);
            for (id tab in tabs) {
                id on = part_of(tab, @"AXValue");
                BOOL now = [on respondsToSelector:@selector(boolValue)] && [on boolValue];
                [lines addObject:[NSString stringWithFormat:@"tab\t%d\t%@", now, escaped(tab_title(tab))]];
            }
        }
        if (t_late) [lines addObject:@"trouble\tslow"];
        return hand_over(lines, out, cap);
    }
}

int32_t vein_moment_tab(uint64_t ref, uint32_t at, const uint8_t *title, uint64_t len) {
    @autoreleasepool {
        if (!AXIsProcessTrusted()) return -1;
        NSString *want = [[NSString alloc] initWithBytes:title length:len encoding:NSUTF8StringEncoding];
        NSRunningApplication *app = app_with(ref);
        if (!want || !app || ref == 0 || app.processIdentifier == getpid()) return 0;
        begin_read();
        id root = CFBridgingRelease(AXUIElementCreateApplication(app.processIdentifier));
        id window = front_window(root);
        NSMutableArray *tabs = [NSMutableArray array];
        int left = M_ELEMENTS;
        if (window) find_tabs(window, 0, &left, tabs);
        // Tabs can have moved since they were listed, so the name decides.
        id tab = at < tabs.count && [tab_title(tabs[at]) isEqualToString:want] ? tabs[at] : nil;
        if (!tab) for (id one in tabs) if ([tab_title(one) isEqualToString:want]) { tab = one; break; }
        if (!tab) return t_late ? -3 : 0;
        AXError said = AXUIElementPerformAction((__bridge AXUIElementRef)tab, kAXPressAction);
        // A slow answer comes after the press.
        BOOL ok = said == kAXErrorSuccess || said == kAXErrorCannotComplete;
        [app activateWithOptions:0];
        return ok ? 1 : 0;
    }
}
