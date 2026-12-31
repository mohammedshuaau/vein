// macOS Touch ID / Apple Watch / passcode authentication via LocalAuthentication.framework (SAFE-07).
#import "vein_mac.h"
#import <LocalAuthentication/LocalAuthentication.h>

int32_t vein_authenticate(const uint8_t *reason, size_t len) {
    NSString *msg = (reason && len > 0)
        ? [[NSString alloc] initWithBytes:reason length:len encoding:NSUTF8StringEncoding]
        : @"Confirm sensitive action in Vein";
    LAContext *ctx = [[LAContext alloc] init];
    NSError *err = nil;
    if (![ctx canEvaluatePolicy:LAPolicyDeviceOwnerAuthentication error:&err]) return 0;
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    __block int32_t allowed = 0;
    [ctx evaluatePolicy:LAPolicyDeviceOwnerAuthentication localizedReason:msg reply:^(BOOL ok, NSError *e) {
        (void)e;
        allowed = ok ? 1 : 0;
        dispatch_semaphore_signal(sem);
    }];
    // Nobody answered: the question goes away as well.
    if (dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(30 * NSEC_PER_SEC))) != 0) { [ctx invalidate]; return 0; }
    return allowed;
}
