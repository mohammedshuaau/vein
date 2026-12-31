// Opening Vein when the user logs in, and keeping it to one copy.
#import "vein_mac.h"
#include <errno.h>
#import <ServiceManagement/ServiceManagement.h>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

// want: 1 turns it on, 0 turns it off, anything else only asks.
// Returns 0 off, 1 on, 2 waiting for the user's approval in System Settings, 3 not possible here.
uint32_t vein_login(uint32_t want) {
    @autoreleasepool {
        // Only an app bundle can be opened at login, not the bare program.
        if (![NSBundle.mainBundle.bundlePath hasSuffix:@".app"]) return 3;
        SMAppService *service = SMAppService.mainAppService;
        NSError *error = nil;
        if (want == 1 && service.status != SMAppServiceStatusEnabled) [service registerAndReturnError:&error];
        if (want == 0 && service.status != SMAppServiceStatusNotRegistered) [service unregisterAndReturnError:&error];
        switch (service.status) {
            case SMAppServiceStatusEnabled: return 1;
            case SMAppServiceStatusRequiresApproval: return 2;
            default: return want == 1 ? 3 : 0;
        }
    }
}

static NSString *const kOpen = @"app.vein.launcher.open";

@interface VeinOnly : NSObject
@end
@implementation VeinOnly
- (void)open:(NSNotification *)note { (void)note; vein_post(EV_OPEN); }
@end

// Returns 1 when this is the only copy that uses `path`. Otherwise it asks the other copy to open, and
// returns 0. Uses O_NOFOLLOW and a random per-instance token inside the 0600 lock file so other local
// processes cannot spoof distributed notifications to summon Vein.
int32_t vein_only(const uint8_t *s, size_t n) {
    static VeinOnly *listener;
    @autoreleasepool {
        NSString *path = [[NSString alloc] initWithBytes:s length:n encoding:NSUTF8StringEncoding];
        if (path.length == 0) return 1;
        int fd = open(path.fileSystemRepresentation, O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0) return 1;  // Better two copies than none.
        NSDistributedNotificationCenter *center = NSDistributedNotificationCenter.defaultCenter;
        BOOL free_lock = flock(fd, LOCK_EX | LOCK_NB) == 0;
        // Some network disks have no locks at all. That is no other copy.
        if (!free_lock && errno != EWOULDBLOCK) { close(fd); return 1; }
        if (!free_lock) {
            char buf[64];
            ssize_t got = pread(fd, buf, sizeof(buf) - 1, 0);
            close(fd);
            if (got > 0) {
                buf[got] = '\0';
                NSString *token = [[NSString stringWithUTF8String:buf]
                    stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
                if (token.length >= 16) {
                    [center postNotificationName:kOpen object:token userInfo:nil deliverImmediately:YES];
                }
            }
            return 0;
        }
        uint8_t raw[16];
        arc4random_buf(raw, sizeof(raw));
        char hex[33];
        static const char kHex[] = "0123456789abcdef";
        for (size_t i = 0; i < sizeof(raw); i++) {
            hex[i * 2] = kHex[raw[i] >> 4];
            hex[i * 2 + 1] = kHex[raw[i] & 0xf];
        }
        hex[32] = '\0';
        if (ftruncate(fd, 0) == 0) {
            ssize_t wrote = pwrite(fd, hex, 32, 0);
            (void)wrote;
        }
        NSString *token = [NSString stringWithUTF8String:hex];
        listener = [VeinOnly new];
        [center addObserver:listener selector:@selector(open:) name:kOpen object:token
            suspensionBehavior:NSNotificationSuspensionBehaviorDeliverImmediately];
        return 1;
    }
}
