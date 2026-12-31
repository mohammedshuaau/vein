// Checks how Vein reads the clipboard on a Mac, on one of its own: copies that come in steps, marks of password managers that come late, and several
// threads that ask at once while another program copies. Built and run by scripts/test-clipboard-mac.sh.
#include "../src/platform/mac/clipboard.m"

static dispatch_semaphore_t g_heard;
void vein_post(uint32_t event) { if (event == EV_CLIP) dispatch_semaphore_signal(g_heard); }
uint64_t vein_clip_read_secret(uint8_t *out, size_t room);

static int bad;
static void check(const char *what, BOOL ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) bad = 1; fflush(stdout); }
static void turn(double seconds) { [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]]; }
static BOOL heard(double seconds) {
    for (double t = 0; t < seconds; t += 0.05) { if (dispatch_semaphore_wait(g_heard, DISPATCH_TIME_NOW) == 0) return YES; turn(0.05); }
    return NO;
}

// Another program that copies: `slow` waits between its steps, `secret` marks last, `many` copies again and again. `long` copies more than is kept, `odd` a kind that
// Vein does not know, and `clear` leaves nothing.
static int other(const char *how) {
    NSPasteboard *b = vein_board();
    if (!strcmp(how, "many")) {
        for (int i = 0; i < 400; i++) @autoreleasepool { [b clearContents]; [b setString:[NSString stringWithFormat:@"copy %d", i] forType:NSPasteboardTypeString]; usleep(12000); }
        return 0;
    }
    [b clearContents];
    if (!strcmp(how, "slow")) usleep(250000);
    if (!strcmp(how, "clear")) return 0;
    if (!strcmp(how, "odd")) { [b setData:NSData.data forType:@"app.vein.probe.odd"]; return 0; }
    if (!strcmp(how, "long")) { [b setString:[@"" stringByPaddingToLength:600000 withString:@"x" startingAtIndex:0] forType:NSPasteboardTypeString]; return 0; }
    [b setString:@"orchid" forType:NSPasteboardTypeString];
    if (!strcmp(how, "secret")) { usleep(20000); [b setData:NSData.data forType:@"org.nspasteboard.ConcealedType"]; }
    return 0;
}

static NSTask *start(NSString *how) {
    NSTask *task = [NSTask new];
    task.executableURL = NSBundle.mainBundle.executableURL;
    task.arguments = @[ how ];
    [task launchAndReturnError:nil];
    return task;
}

static NSString *taken(uint32_t *kind) {
    static uint8_t room[4096];
    *kind = vein_clip_take();
    uint64_t n = vein_clip_get(0, room, sizeof room);
    return n <= sizeof room ? [[NSString alloc] initWithBytes:room length:(NSUInteger)n encoding:NSUTF8StringEncoding] : nil;
}

int main(int count, char **words) {
    @autoreleasepool {
        if (count > 1) return other(words[1]);
        g_heard = dispatch_semaphore_create(0);
        uint32_t kind = 0;
        [vein_board() clearContents];
        [vein_board() setString:@"from before" forType:NSPasteboardTypeString];
        vein_clip_watch(1);
        check("what was there before is not taken", !heard(0.7));
        start(@"plain"); check("a copy is heard", heard(3) && [taken(&kind) isEqual:@"orchid"] && kind == 1);
        start(@"slow"); check("one that comes in steps is heard too", heard(3) && [taken(&kind) isEqual:@"orchid"] && kind == 1);
        start(@"secret"); check("of one that is marked as secret at the end only that it is there", heard(3) && [taken(&kind) length] == 0 && kind == 4);
        for (NSString *how in @[ @"long", @"odd", @"clear" ]) {
            start(how); check([NSString stringWithFormat:@"the same of what is not kept: %@", how].UTF8String, heard(4) && [taken(&kind) length] == 0 && kind == 4);
        }
        NSData *large = [[@"" stringByPaddingToLength:600000 withString:@"y" startingAtIndex:0] dataUsingEncoding:NSUTF8StringEncoding];
        check("Vein's own long copy is not told as a stranger's", vein_copy(large.bytes, large.length) == 1 && !(heard(0.8) && [taken(&kind) length] == 0 && kind));
        check("nor its own secret, which the place that copies it tells", vein_copy_secret((const uint8_t *)"hush", 4) == 1 && !(heard(0.8) && (taken(&kind), kind)));
        check("Vein's own copy is not", vein_copy((const uint8_t *)"mine", 4) == 1 && !(heard(0.8) && [taken(&kind) length] && kind));
        uint8_t key[64];
        check("it can be read as a key", vein_clip_read_secret(key, sizeof key) == 4 && !memcmp(key, "mine", 4));

        // Before, two threads that read after the same copy ended the program within seconds.
        __block _Atomic int stop = 0;
        __block _Atomic int reads = 0;
        dispatch_group_t all = dispatch_group_create();
        for (int i = 0; i < 3; i++) dispatch_group_async(all, dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{
            static uint8_t room[3][4096];
            while (!stop) { vein_clip_read_secret(room[i], sizeof room[i]); vein_copied_files(room[i], sizeof room[i]); reads++; }
        });
        NSTask *many = start(@"many");
        while (many.running) turn(0.05);
        stop = 1;
        while (dispatch_group_wait(all, DISPATCH_TIME_NOW) != 0) turn(0.05);
        check("three threads ask while another program copies", reads > 100);
        // Nothing stays long enough to be read until the last one.
        BOOL last = NO;
        while (heard(0.6)) last = [taken(&kind) isEqual:@"copy 399"];
        check("and the last copy is there", last);
        vein_clip_watch(0);
        while (dispatch_semaphore_wait(g_heard, DISPATCH_TIME_NOW) == 0) {}
        start(@"plain"); check("nothing is heard once it is off", !heard(0.8));
        [vein_board() releaseGlobally];
    }
    return bad;
}
