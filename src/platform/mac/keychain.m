// OS keychain storage (Security.framework) and direct secret clipboard read on macOS.
#import "vein_mac.h"
#import <Security/Security.h>
#include <os/lock.h>
#include <stdlib.h>
#include <string.h>

static NSString *const kService = @"app.vein.launcher";
static const size_t kSecretMax = 8192;
#include "provider_session.h"

// Isolated in-memory secret store used only during automated tests.
static os_unfair_lock g_mem_lock = OS_UNFAIR_LOCK_INIT;
static NSMutableDictionary<NSString *, NSData *> *g_mem_store;

static BOOL use_memory_keychain(void) {
    const char *kc = getenv("VEIN_KEYCHAIN");
    if (kc && strcmp(kc, "memory") == 0) return YES;
    const char *pb = getenv("VEIN_PASTEBOARD");
    return pb && *pb;
}

static NSString *str_of(const uint8_t *s, size_t n) {
    if (!s || n == 0 || n > 256) return nil;
    return [[NSString alloc] initWithBytes:s length:n encoding:NSUTF8StringEncoding];
}

int32_t vein_secret_set(const uint8_t *acct, size_t acct_n, const uint8_t *val, size_t val_n) {
    @autoreleasepool {
        NSString *account = str_of(acct, acct_n);
        if (!account || !val || val_n == 0 || val_n > kSecretMax) return 0;
        if ([account hasPrefix:@"ai-key:"]) clear_provider_session();
        NSData *secret = [NSData dataWithBytes:val length:val_n];
        if (use_memory_keychain()) {
            os_unfair_lock_lock(&g_mem_lock);
            if (!g_mem_store) g_mem_store = [NSMutableDictionary dictionary];
            g_mem_store[account] = secret;
            os_unfair_lock_unlock(&g_mem_lock);
            return 1;
        }
        NSDictionary *query = @{
            (__bridge id)kSecClass : (__bridge id)kSecClassGenericPassword,
            (__bridge id)kSecAttrService : kService,
            (__bridge id)kSecAttrAccount : account,
        };
        NSDictionary *attrs = @{
            (__bridge id)kSecValueData : secret,
            (__bridge id)kSecAttrAccessible : (__bridge id)kSecAttrAccessibleWhenUnlockedThisDeviceOnly,
        };
        OSStatus st = SecItemUpdate((__bridge CFDictionaryRef)query, (__bridge CFDictionaryRef)attrs);
        if (st == errSecItemNotFound) {
            NSMutableDictionary *add = [query mutableCopy];
            [add addEntriesFromDictionary:attrs];
            st = SecItemAdd((__bridge CFDictionaryRef)add, NULL);
        }
        return st == errSecSuccess ? 1 : 0;
    }
}

uint64_t vein_secret_get(const uint8_t *acct, size_t acct_n, uint8_t *out, size_t room) {
    @autoreleasepool {
        NSString *account = str_of(acct, acct_n);
        if (!account) return 0;
        if (use_memory_keychain()) {
            os_unfair_lock_lock(&g_mem_lock);
            NSData *found = g_mem_store ? g_mem_store[account] : nil;
            os_unfair_lock_unlock(&g_mem_lock);
            if (!found || found.length == 0) return 0;
            if (out && room >= found.length) memcpy(out, found.bytes, found.length);
            return (uint64_t)found.length;
        }
        NSDate *revision = nil;
        uint64_t generation = 0;
        BOOL provider = [account hasPrefix:@"ai-key:"] && out && room;
        if (provider) {
            observe_provider_session();
            OSStatus status = key_revision(account, &revision);
            size_t n = provider_read(account, revision, out, room, &generation);
            if (n || status == errSecItemNotFound) return n;
        }
        NSDictionary *query = @{
            (__bridge id)kSecClass : (__bridge id)kSecClassGenericPassword,
            (__bridge id)kSecAttrService : kService,
            (__bridge id)kSecAttrAccount : account,
            (__bridge id)kSecReturnData : @YES,
            (__bridge id)kSecMatchLimit : (__bridge id)kSecMatchLimitOne,
        };
        CFTypeRef result = NULL;
        OSStatus st = SecItemCopyMatching((__bridge CFDictionaryRef)query, &result);
        if (st != errSecSuccess || !result) return 0;
        NSData *data = (__bridge_transfer NSData *)result;
        if (out && room >= data.length && data.length > 0) memcpy(out, data.bytes, data.length);
        if (provider && revision && data.length <= room) provider_store(account, revision, data, generation);
        return (uint64_t)data.length;
    }
}

int32_t vein_secret_del(const uint8_t *acct, size_t acct_n) {
    @autoreleasepool {
        NSString *account = str_of(acct, acct_n);
        if (!account) return 0;
        if ([account hasPrefix:@"ai-key:"]) clear_provider_session();
        if (use_memory_keychain()) {
            os_unfair_lock_lock(&g_mem_lock);
            if (g_mem_store) [g_mem_store removeObjectForKey:account];
            os_unfair_lock_unlock(&g_mem_lock);
            return 1;
        }
        NSDictionary *query = @{
            (__bridge id)kSecClass : (__bridge id)kSecClassGenericPassword,
            (__bridge id)kSecAttrService : kService,
            (__bridge id)kSecAttrAccount : account,
        };
        OSStatus st = SecItemDelete((__bridge CFDictionaryRef)query);
        return (st == errSecSuccess || st == errSecItemNotFound) ? 1 : 0;
    }
}

uint64_t vein_clip_read_secret(uint8_t *out, size_t room) {
    __block NSData *data = nil;
    vein_on_main(^{ data = [[vein_board() stringForType:NSPasteboardTypeString] dataUsingEncoding:NSUTF8StringEncoding]; });
    if (data.length == 0 || data.length > kSecretMax) return 0;
    if (out && room >= data.length) memcpy(out, data.bytes, data.length);
    return data.length;
}

int32_t vein_secret_status(const uint8_t *acct, size_t acct_n) {
    @autoreleasepool {
        NSString *account = str_of(acct, acct_n);
        if (!account) return -1;
        if (use_memory_keychain()) return vein_secret_get(acct, acct_n, NULL, 0) > 0;
        OSStatus status = key_revision(account, NULL);
        return status == errSecSuccess ? 1 : status == errSecItemNotFound ? 0 : -1;
    }
}

int32_t vein_secret_missing(const uint8_t *acct, size_t acct_n) { return vein_secret_status(acct, acct_n) == 0; }
