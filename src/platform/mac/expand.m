// Keywords that are typed in other apps. A thread of its own hears the keys, keeps only the last letters (src/platform/keys_ring.h) and forgets them early.
// It can only listen: nothing is changed or held back.
#import "vein_mac.h"
#import <Carbon/Carbon.h>
#include <os/lock.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include "../keys_ring.h"

enum { WATCHES = 1, FAILED = 0, NO_PERMISSION = -1, LETTERS_AT_ONCE = 48 };
// Marks the keys that Vein presses here, so that they are not taken for the user's.
static const int64_t OWN_KEYS = 0x5665696E;
static const double QUIET = 10, FOUND_LASTS = 2, ERASE_LASTS = 10;
// An app that hangs must not hold the thread.
static const float FOCUS_PATIENCE = 0.25f;

// Guards everything below it but the atomics. Never held while another app is asked.
static os_unfair_lock g_lock = OS_UNFAIR_LOCK_INIT;
static KeysWords g_words;
static KeysRing g_ring;
static uint8_t *g_text;
static size_t g_size;
// What was found, for which app, when, and how many keys and clicks there had been.
static uint8_t g_found[KEYS_WORD_BYTES];
static size_t g_found_size;
static pid_t g_found_in, g_erase_in;
static double g_found_at;
static uint64_t g_moves, g_found_moves;
// Whether the place that is typed into was looked at since the letters were forgotten, and is one for passwords.
static bool g_looked, g_secret;
static CFDataRef g_layout;
static UInt32 g_dead;
// Letters of an input method such as Pinyin are not the ones on the keys.
static bool g_composes;
static _Atomic pid_t g_front;
static atomic_bool g_own_key;

// Starting and stopping.
static pthread_mutex_t g_control = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_thread;
static CFMachPortRef g_tap;
static CFRunLoopRef g_loop;
static CFRunLoopTimerRef g_quiet;

static double now(void) { return NSProcessInfo.processInfo.systemUptime; }

static void forget_locked(void) { keys_forget(&g_ring); g_looked = g_secret = false; g_dead = 0; }

static void drop_found_locked(void) { keys_wipe(g_found, sizeof g_found); g_found_size = 0; }

static void forget(void) {
    os_unfair_lock_lock(&g_lock);
    g_moves++;
    forget_locked();
    os_unfair_lock_unlock(&g_lock);
}

// Whether what is typed into is a field for passwords. The system says so for most of them, and Accessibility for the rest.
static bool secret_place(pid_t pid) {
    if (IsSecureEventInputEnabled()) return true;
    if (pid <= 0 || pid == getpid() || !AXIsProcessTrusted()) return false;
    double since = now();
    CFTypeRef used = NULL, kind = NULL;
    AXUIElementRef app = AXUIElementCreateApplication(pid);
    AXUIElementSetMessagingTimeout(app, FOCUS_PATIENCE);
    AXError said = AXUIElementCopyAttributeValue(app, kAXFocusedUIElementAttribute, &used);
    if (said == kAXErrorSuccess && used && CFGetTypeID(used) == AXUIElementGetTypeID()) {
        AXUIElementSetMessagingTimeout((AXUIElementRef)used, FOCUS_PATIENCE);
        said = AXUIElementCopyAttributeValue((AXUIElementRef)used, kAXSubroleAttribute, &kind);
    }
    // Without an answer in time it could be one. Apps that know nothing of Accessibility say so at once.
    bool secret = (kind && CFEqual(kind, kAXSecureTextFieldSubrole)) || (said == kAXErrorCannotComplete && now() - since > FOCUS_PATIENCE * 0.8);
    if (kind) CFRelease(kind);
    if (used) CFRelease(used);
    CFRelease(app);
    return secret;
}

// The letters that a key gives. Accents that wait for their letter are put together here, because the event knows only its own key.
static UniCharCount letters_locked(CGEventRef event, UniChar out[LETTERS_AT_ONCE]) {
    UniCharCount direct = 0, count = 0;
    CGEventKeyboardGetUnicodeString(event, LETTERS_AT_ONCE, &direct, out);
    if (direct > LETTERS_AT_ONCE) { forget_locked(); return 0; }
    if (!g_layout) return direct;
    CGEventFlags held = CGEventGetFlags(event);
    UInt32 mods = ((held & kCGEventFlagMaskShift ? shiftKey : 0) | (held & kCGEventFlagMaskAlphaShift ? alphaLock : 0) | (held & kCGEventFlagMaskAlternate ? optionKey : 0)) >> 8;
    UniChar made[8];
    bool waited = g_dead != 0;
    OSStatus said = UCKeyTranslate((const UCKeyboardLayout *)CFDataGetBytePtr(g_layout), (UInt16)CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode), kUCKeyActionDown, mods,
        (UInt32)CGEventGetIntegerValueField(event, kCGKeyboardEventKeyboardType), 0, &g_dead, 8, &count, made);
    // Something stays in there also when the accent has got its letter.
    if (said != noErr || count > 0) g_dead = 0;
    if (said != noErr) return direct;
    if (waited) { memcpy(out, made, count * sizeof made[0]); keys_wipe(made, sizeof made); return count; }
    keys_wipe(made, sizeof made);
    return g_dead ? 0 : direct;
}

// Returns true when a keyword is complete.
static bool type_locked(CGEventRef event) {
    int64_t key = CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode);
    if (key == kVK_Delete) {
        if (CGEventGetFlags(event) & kCGEventFlagMaskAlternate) forget_locked();
        else if (g_dead) g_dead = 0;
        else keys_back(&g_ring);
        return false;
    }
    UniChar letters[LETTERS_AT_ONCE];
    UniCharCount count = letters_locked(event, letters);
    // Arrows and the keys beside them are letters of a private range for AppKit.
    for (UniCharCount i = 0; i < count; i++) if (letters[i] >= 0xF700 && letters[i] < 0xF800) letters[i] = 0;
    keys_add16(&g_ring, letters, count, g_words.longest);
    keys_wipe(letters, sizeof letters);
    // Return and Tab can lead to another field, so the next letter looks again.
    if (g_ring.count == 0 && !g_dead) forget_locked();
    return count > 0 && keys_match(&g_ring, &g_words) >= 0;
}

static void note_key(CGEventRef event) {
    pid_t front = atomic_load(&g_front), to = (pid_t)CGEventGetIntegerValueField(event, kCGEventTargetUnixProcessID);
    bool shortcut = (CGEventGetFlags(event) & (kCGEventFlagMaskCommand | kCGEventFlagMaskControl)) != 0;
    if (shortcut || atomic_load(&g_own_key) || front <= 0 || front == getpid() || to == getpid() || IsSecureEventInputEnabled()) { forget(); return; }
    os_unfair_lock_lock(&g_lock);
    uint64_t before = ++g_moves;
    bool looked = g_looked, secret = g_secret, composes = g_composes;
    os_unfair_lock_unlock(&g_lock);
    if (!looked) secret = secret_place(front);
    os_unfair_lock_lock(&g_lock);
    // Another app came to the front meanwhile. What was found out is about the one before.
    if (g_moves != before) { forget_locked(); os_unfair_lock_unlock(&g_lock); return; }
    g_looked = true;
    g_secret = secret;
    bool whole = !secret && !composes && type_locked(event);
    uint64_t moves = g_moves;
    os_unfair_lock_unlock(&g_lock);
    if (g_quiet) CFRunLoopTimerSetNextFireDate(g_quiet, CFAbsoluteTimeGetCurrent() + QUIET);
    if (!whole) return;
    // Looked at again, because a page can move on to the next field by itself.
    bool bad = secret_place(front);
    os_unfair_lock_lock(&g_lock);
    int32_t at = bad ? -1 : keys_match(&g_ring, &g_words);
    if (at >= 0) {
        drop_found_locked();
        g_found_size = g_words.bytes[at];
        memcpy(g_found, g_words.text + g_words.at[at], g_found_size);
        g_found_in = front;
        g_found_at = now();
        g_found_moves = moves;
    }
    forget_locked();
    os_unfair_lock_unlock(&g_lock);
    if (at >= 0) vein_post(EV_EXPAND);
}

static CGEventRef heard(CGEventTapProxy proxy, CGEventType type, CGEventRef event, void *context) {
    (void)proxy; (void)context;
    @autoreleasepool {
        if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput) {
            forget();
            if (g_tap) CGEventTapEnable(g_tap, true);
        } else if (CGEventGetIntegerValueField(event, kCGEventSourceUserData) != OWN_KEYS) {
            if (type == kCGEventKeyDown) note_key(event);
            else forget();
        }
    }
    return event;
}

static void quiet_now(CFRunLoopTimerRef timer, void *context) {
    (void)timer; (void)context;
    os_unfair_lock_lock(&g_lock);
    forget_locked();
    if (now() - g_found_at > FOUND_LASTS) drop_found_locked();
    os_unfair_lock_unlock(&g_lock);
}

static void *listen_to_keys(void *ready) {
    pthread_setname_np("vein.keys");
    CFRunLoopSourceRef source = CFMachPortCreateRunLoopSource(NULL, g_tap, 0);
    g_loop = CFRunLoopGetCurrent();
    if (source) CFRunLoopAddSource(g_loop, source, kCFRunLoopCommonModes);
    CFRunLoopAddTimer(g_loop, g_quiet, kCFRunLoopCommonModes);
    // Only once the loop runs can it be stopped.
    dispatch_semaphore_t it = (__bridge dispatch_semaphore_t)ready;
    CFRunLoopPerformBlock(g_loop, kCFRunLoopDefaultMode, ^{ dispatch_semaphore_signal(it); });
    CFRunLoopRun();
    if (source) { CFRunLoopSourceInvalidate(source); CFRelease(source); }
    return NULL;
}

// The layout may only be asked for on the main thread.
static void read_layout(void) {
    TISInputSourceRef source = TISCopyCurrentKeyboardInputSource(), keys = TISCopyCurrentKeyboardLayoutInputSource();
    CFStringRef type = source ? TISGetInputSourceProperty(source, kTISPropertyInputSourceType) : NULL;
    CFDataRef data = keys ? TISGetInputSourceProperty(keys, kTISPropertyUnicodeKeyLayoutData) : NULL, old = NULL;
    os_unfair_lock_lock(&g_lock);
    old = g_layout;
    g_layout = data ? CFRetain(data) : NULL;
    g_composes = type && !CFEqual(type, kTISTypeKeyboardLayout);
    forget_locked();
    os_unfair_lock_unlock(&g_lock);
    if (old) CFRelease(old);
    if (source) CFRelease(source);
    if (keys) CFRelease(keys);
}

static void layout_changed(CFNotificationCenterRef center, void *observer, CFNotificationName name, const void *object, CFDictionaryRef info) {
    (void)center; (void)observer; (void)name; (void)object; (void)info;
    read_layout();
}

// On the main thread. What the thread of the keys has to know about the desktop is told by the system.
static void look_around(void) {
    static bool done;
    atomic_store(&g_front, NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier);
    atomic_store(&g_own_key, NSApp.keyWindow != nil);
    read_layout();
    if (done) return;
    done = true;
    [NSWorkspace.sharedWorkspace.notificationCenter addObserverForName:NSWorkspaceDidActivateApplicationNotification object:nil queue:nil usingBlock:^(NSNotification *note) {
        atomic_store(&g_front, [(NSRunningApplication *)note.userInfo[NSWorkspaceApplicationKey] processIdentifier]);
        forget();
    }];
    // The launcher takes the keyboard and leaves the other app in front.
    [NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidBecomeKeyNotification object:nil queue:nil usingBlock:^(NSNotification *note) { (void)note; atomic_store(&g_own_key, true); forget(); }];
    [NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidResignKeyNotification object:nil queue:nil usingBlock:^(NSNotification *note) { (void)note; atomic_store(&g_own_key, false); forget(); }];
    // The ordinary way tells an app that is not in front only later.
    CFNotificationCenterAddObserver(CFNotificationCenterGetDistributedCenter(), &g_layout, layout_changed, kTISNotifySelectedKeyboardInputSourceChanged, NULL, CFNotificationSuspensionBehaviorDeliverImmediately);
}

// Takes other keywords and gives back the memory of the old ones.
static uint32_t take_words(const uint8_t *words, size_t n) {
    uint8_t *text = n ? malloc(n) : NULL;
    if (text) memcpy(text, words, n);
    os_unfair_lock_lock(&g_lock);
    uint8_t *old = g_text;
    size_t size = g_size;
    g_text = text;
    g_size = text ? n : 0;
    uint32_t count = keys_list(&g_words, g_text, g_size);
    forget_locked();
    drop_found_locked();
    g_erase_in = 0;
    os_unfair_lock_unlock(&g_lock);
    keys_wipe(old, size);
    free(old);
    return count;
}

static void stop_listening(void) {
    if (!g_tap) return;
    CGEventTapEnable(g_tap, false);
    if (g_loop) { CFRunLoopStop(g_loop); pthread_join(g_thread, NULL); g_loop = NULL; }
    CFMachPortInvalidate(g_tap);
    CFRelease(g_tap);
    g_tap = NULL;
    if (g_quiet) { CFRunLoopTimerInvalidate(g_quiet); CFRelease(g_quiet); g_quiet = NULL; }
}

static int32_t start_listening(void) {
    if (g_tap && CGEventTapIsEnabled(g_tap)) return WATCHES;
    stop_listening();
    vein_on_main(^{ look_around(); });
    CGEventMask what = CGEventMaskBit(kCGEventKeyDown) | CGEventMaskBit(kCGEventLeftMouseDown) | CGEventMaskBit(kCGEventRightMouseDown) | CGEventMaskBit(kCGEventOtherMouseDown);
    g_tap = CGEventTapCreate(kCGSessionEventTap, kCGTailAppendEventTap, kCGEventTapOptionListenOnly, what, heard, NULL);
    if (!g_tap) return NO_PERMISSION;
    g_quiet = CFRunLoopTimerCreate(NULL, CFAbsoluteTimeGetCurrent() + QUIET, 1e9, 0, 0, quiet_now, NULL);
    dispatch_semaphore_t ready = dispatch_semaphore_create(0);
    if (!g_quiet || pthread_create(&g_thread, NULL, listen_to_keys, (__bridge void *)ready) != 0) { stop_listening(); return FAILED; }
    dispatch_semaphore_wait(ready, DISPATCH_TIME_FOREVER);
    return WATCHES;
}

int32_t vein_expand_watch(const uint8_t *words, size_t n, uint32_t ask) {
    @autoreleasepool {
        if (n > KEYS_TEXT || (n && !words)) return FAILED;
        pthread_mutex_lock(&g_control);
        int32_t answer = WATCHES;
        if (take_words(words, n) == 0) stop_listening();
        else {
            // Who may use Accessibility may hear keys as well.
            bool may = CGPreflightListenEventAccess() || AXIsProcessTrusted();
            if (!may && ask == 1) may = CGRequestListenEventAccess();
            answer = may ? start_listening() : NO_PERMISSION;
            if (answer != WATCHES) { stop_listening(); take_words(NULL, 0); }
        }
        pthread_mutex_unlock(&g_control);
        return answer;
    }
}

static pid_t front_now(void) { return atomic_load(&g_own_key) ? 0 : NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier; }

uint64_t vein_expand_found(uint8_t *out, uint64_t room) {
    @autoreleasepool {
        os_unfair_lock_lock(&g_lock);
        size_t size = g_found_size;
        pid_t in = g_found_in;
        os_unfair_lock_unlock(&g_lock);
        if (size == 0) return 0;
        bool fits = front_now() == in && !secret_place(in);
        os_unfair_lock_lock(&g_lock);
        size = g_found_size;
        if (!fits || g_found_in != in || now() - g_found_at > FOUND_LASTS) size = 0;
        if (size && out && room >= size) { memcpy(out, g_found, size); g_erase_in = in; }
        if (!size || (out && room >= size)) drop_found_locked();
        os_unfair_lock_unlock(&g_lock);
        return size;
    }
}

int32_t vein_erase(uint32_t count) {
    @autoreleasepool {
        if (count > KEYS_LETTERS) return FAILED;
        if (!AXIsProcessTrusted()) return NO_PERMISSION;
        // Only for the keyword that was handed out last, and only while nothing was typed or clicked since: anything else would delete what is not Vein's.
        os_unfair_lock_lock(&g_lock);
        pid_t in = g_moves == g_found_moves && now() - g_found_at < ERASE_LASTS ? g_erase_in : 0;
        g_erase_in = 0;
        os_unfair_lock_unlock(&g_lock);
        if (in <= 0 || front_now() != in || secret_place(in)) return FAILED;
        CGEventSourceRef source = CGEventSourceCreate(kCGEventSourceStatePrivate);
        if (!source) return FAILED;
        CGEventSourceSetUserData(source, OWN_KEYS);
        for (uint32_t i = 0; i < count * 2; i++) {
            CGEventRef key = CGEventCreateKeyboardEvent(source, kVK_Delete, i % 2 == 0);
            if (!key) { CFRelease(source); return FAILED; }
            // A key that is still held would delete whole words.
            CGEventSetFlags(key, 0);
            CGEventPost(kCGHIDEventTap, key);
            CFRelease(key);
        }
        CFRelease(source);
        return 1;
    }
}
