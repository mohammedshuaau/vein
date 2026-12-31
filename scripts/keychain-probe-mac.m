// Exercise the real adapter with fake Security.framework operations. Never query a user keychain.
#import <Security/Security.h>
#import <Foundation/Foundation.h>
#import <LocalAuthentication/LocalAuthentication.h>
#include <assert.h>
static int reads;
static int revision = 1;
static BOOL denied;
static OSStatus fake_lookup(CFDictionaryRef query, CFTypeRef *result) {
    NSDictionary *q = (__bridge NSDictionary *)query;
    if (!revision) return errSecItemNotFound;
    if (q[(__bridge id)kSecReturnAttributes]) {
        assert(!q[(__bridge id)kSecReturnData]);
        LAContext *context = q[(__bridge id)kSecUseAuthenticationContext];
        assert(context.interactionNotAllowed);
        *result = CFBridgingRetain(@{(__bridge id)kSecAttrModificationDate : [NSDate dateWithTimeIntervalSince1970:revision]});
    } else {
        reads++;
        if (denied) return errSecAuthFailed;
        uint8_t bytes[] = { 1, 2, 3, (uint8_t)revision };
        *result = CFBridgingRetain([NSData dataWithBytes:bytes length:sizeof(bytes)]);
    }
    return errSecSuccess;
}
#define SecItemCopyMatching fake_lookup
#define SecItemUpdate(q, a) ((void)(q), (void)(a), errSecSuccess)
#define SecItemAdd(q, r) errSecSuccess
#define SecItemDelete(q) ((void)(q), errSecSuccess)
#include "../src/platform/mac/keychain.m"
// Only named here. Nothing in this check reads a clipboard.
NSPasteboard *vein_board(void) { return nil; }
void vein_on_main(dispatch_block_t work) { work(); }

int main(void) {
    @autoreleasepool {
        unsetenv("VEIN_KEYCHAIN");
        unsetenv("VEIN_PASTEBOARD");
        uint8_t account[] = "ai-key:fixture", out[16] = {0};
        size_t n = sizeof(account) - 1;
        assert(vein_secret_get(account,n,out,sizeof(out)) == 4);
        assert(vein_secret_get(account,n,out,sizeof(out)) == 4);
        assert(reads == 1);
        assert(vein_secret_status(account,n) == 1 && reads == 1);
        revision++;
        assert(vein_secret_get(account,n,out,sizeof(out)) == 4 && out[3] == 2 && reads == 2);
        revision = 0;
        assert(vein_secret_get(account,n,out,sizeof(out)) == 0 && !session_bytes);
        revision = 3;
        denied = YES;
        assert(!vein_secret_get(account,n,out,sizeof(out)) && !session_bytes);
        denied = NO;
        assert(vein_secret_get(account,n,out,sizeof(out)) == 4 && session_bytes);
        assert(vein_secret_set(account,n,out,4) == 1 && !session_bytes);
        assert(vein_secret_get(account,n,out,sizeof(out)) == 4 && session_bytes);
        assert(vein_secret_del(account,n) == 1 && !session_bytes);
        assert(vein_secret_get(account,n,out,sizeof(out)) == 4);
        uint8_t other[] = "ai-key:another";
        int before = reads;
        assert(vein_secret_get(other,sizeof(other)-1,out,sizeof(out)) == 4 && reads == before+1);
        session_until = 0;
        assert(vein_secret_get(other,sizeof(other)-1,out,sizeof(out)) == 4 && reads == before+2);
        uint64_t old = session_generation;
        [NSWorkspace.sharedWorkspace.notificationCenter postNotificationName:NSWorkspaceWillSleepNotification object:nil];
        assert(!session_bytes);
        provider_store(@"ai-key:another", [NSDate date], [NSData dataWithBytes:out length:4], old);
        assert(!session_bytes);
        assert(vein_secret_get(account,n,out,sizeof(out)) == 4);
        [NSWorkspace.sharedWorkspace.notificationCenter postNotificationName:NSWorkspaceSessionDidResignActiveNotification object:nil];
        assert(!session_bytes);
        uint8_t vault[] = "vein.storage.key";
        assert(vein_secret_get(vault,sizeof(vault)-1,out,sizeof(out)) == 4 && !session_bytes);
        puts("Provider session passed: reuse, status, revocation, denial, changes, expiry, sleep, session, stale generation, vault isolation");
    }
    return 0;
}
