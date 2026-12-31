// Exercise the actual workspace notification with the temporary, windowless Orchid fixture.
#import <AppKit/AppKit.h>

int32_t vein_watch_launch(const uint8_t *, size_t, uint32_t);
static uint32_t seen;

void vein_post(uint32_t event) { seen = event; }

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc != 2) return 2;
        [NSApplication sharedApplication];
        if (!vein_watch_launch((const uint8_t *)argv[1], strlen(argv[1]), 123)) return 3;
        NSTask *task = [NSTask new];
        NSString *bundle = [NSString stringWithUTF8String:argv[1]];
        task.executableURL = [NSURL fileURLWithPath:[bundle stringByAppendingString:@"/Contents/MacOS/Orchid"]];
        NSError *error = nil;
        if (![task launchAndReturnError:&error]) return 4;
        NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:5];
        while (!seen && deadline.timeIntervalSinceNow > 0) {
            [[NSRunLoop mainRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.1]];
        }
        vein_watch_launch(NULL, 0, 123);
        printf("Launch event %x\n", seen);
        return seen == 0x4000007b ? 0 : 1;
    }
}
