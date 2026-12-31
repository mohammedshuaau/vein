// One provider only. Do not retain vault keys, clipboard contents or failed lookups.
#pragma once
#import <LocalAuthentication/LocalAuthentication.h>
#include <sys/mman.h>

static os_unfair_lock session_lock = OS_UNFAIR_LOCK_INIT;
static NSString *session_account;
static NSDate *session_revision;
static uint8_t *session_bytes;
static size_t session_length;
static uint64_t session_generation;
static NSTimeInterval session_until;
static dispatch_source_t session_timer;

static void clear_session_locked(void) {
    session_generation++;
    if (session_bytes) {
        memset_s(session_bytes, kSecretMax, 0, kSecretMax);
        munlock(session_bytes, kSecretMax);
        munmap(session_bytes, kSecretMax);
        session_bytes = NULL;
    }
    session_account = nil;
    session_revision = nil;
    session_length = 0;
    session_until = 0;
    if (session_timer) {
        dispatch_source_cancel(session_timer);
        session_timer = nil;
    }
}

static void clear_provider_session(void) {
    os_unfair_lock_lock(&session_lock);
    clear_session_locked();
    os_unfair_lock_unlock(&session_lock);
}

static void observe_provider_session(void) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        void (^clear)(NSNotification *) = ^(NSNotification *note) {
            (void)note;
            clear_provider_session();
        };
        NSNotificationCenter *workspace = NSWorkspace.sharedWorkspace.notificationCenter;
        for (NSString *name in @[NSWorkspaceWillSleepNotification, NSWorkspaceScreensDidSleepNotification,
                                 NSWorkspaceSessionDidResignActiveNotification, NSWorkspaceWillPowerOffNotification]) {
            [workspace addObserverForName:name object:nil queue:nil usingBlock:clear];
        }
        [NSDistributedNotificationCenter.defaultCenter addObserverForName:@"com.apple.screenIsLocked"
            object:nil queue:nil usingBlock:clear];
        [NSNotificationCenter.defaultCenter addObserverForName:NSApplicationWillTerminateNotification
            object:nil queue:nil usingBlock:clear];
        atexit(clear_provider_session);
    });
}

// A status check asks for metadata only. If unavailable, never trust a cached key.
static OSStatus key_revision(NSString *account, NSDate **revision) {
    LAContext *context = [LAContext new];
    context.interactionNotAllowed = YES;
    NSDictionary *q = @{
        (__bridge id)kSecClass : (__bridge id)kSecClassGenericPassword,
        (__bridge id)kSecAttrService : kService,
        (__bridge id)kSecAttrAccount : account,
        (__bridge id)kSecReturnAttributes : @YES,
        (__bridge id)kSecUseAuthenticationContext : context,
        (__bridge id)kSecMatchLimit : (__bridge id)kSecMatchLimitOne
    };
    CFTypeRef result = NULL;
    OSStatus status = SecItemCopyMatching((__bridge CFDictionaryRef)q, &result);
    NSDictionary *attrs = CFBridgingRelease(result);
    if (status == errSecSuccess && revision) *revision = attrs[(__bridge id)kSecAttrModificationDate];
    return status;
}

static size_t provider_read(NSString *account, NSDate *revision, uint8_t *out, size_t room, uint64_t *generation) {
    os_unfair_lock_lock(&session_lock);
    if (session_bytes && (![session_account isEqualToString:account] || ![session_revision isEqual:revision]
        || NSProcessInfo.processInfo.systemUptime >= session_until)) clear_session_locked();
    size_t n = session_length;
    if (n && out && room >= n) memcpy(out, session_bytes, n);
    *generation = session_generation;
    os_unfair_lock_unlock(&session_lock);
    return n;
}

static void provider_store(NSString *account, NSDate *revision, NSData *value, uint64_t generation) {
    if (!revision || !value.length || value.length > kSecretMax) return;
    os_unfair_lock_lock(&session_lock);
    // A lock, deletion or replacement during the authorization dialog wins.
    if (generation == session_generation) {
        clear_session_locked();
        void *page = mmap(NULL, kSecretMax, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        if (page != MAP_FAILED) {
            if (mlock(page, kSecretMax) != 0 || minherit(page, kSecretMax, VM_INHERIT_NONE) != 0) {
                munmap(page, kSecretMax);
            } else {
                session_bytes = page;
                session_length = value.length;
                memcpy(session_bytes, value.bytes, session_length);
                session_account = [account copy];
                session_revision = revision;
                const int seconds = 15 * 60;
                session_until = NSProcessInfo.processInfo.systemUptime + seconds;
                uint64_t token = session_generation;
                session_timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_global_queue(QOS_CLASS_UTILITY, 0));
                dispatch_source_set_timer(session_timer, dispatch_time(DISPATCH_TIME_NOW, seconds * NSEC_PER_SEC), DISPATCH_TIME_FOREVER, 0);
                dispatch_source_set_event_handler(session_timer, ^{
                    os_unfair_lock_lock(&session_lock);
                    if (session_generation == token) clear_session_locked();
                    os_unfair_lock_unlock(&session_lock);
                });
                dispatch_resume(session_timer);
            }
        }
    }
    os_unfair_lock_unlock(&session_lock);
}
