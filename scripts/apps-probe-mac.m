// Checks src/platform/mac/apps.m with an app, a job file and a program that belong to this test. Argument: a folder on a disk of its own.
#import <Foundation/Foundation.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

uint64_t vein_app_facts(const uint8_t *, uint64_t, uint32_t, uint8_t *, uint64_t);
int32_t vein_app_known(const uint8_t *, uint64_t, const uint8_t *, uint64_t);
uint64_t vein_running_apps(uint8_t *, uint64_t);
uint64_t vein_login_programs(const uint8_t *, uint64_t, uint8_t *, uint64_t);
int32_t vein_end_process(uint32_t, const uint8_t *, uint64_t, uint32_t);
uint64_t vein_trash(const uint8_t *, uint64_t, uint8_t *, uint64_t);

static uint8_t room[1 << 20];
static int bad;
static void check(const char *what, BOOL ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) bad = 1; }
static NSString *said(uint64_t n) { return n > sizeof room ? @"" : [[NSString alloc] initWithBytes:room length:n encoding:NSUTF8StringEncoding]; }
#define TEXT(s) (const uint8_t *)(s).UTF8String, strlen((s).UTF8String)

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc != 2) return 2;
        NSString *root = @(argv[1]);
        NSFileManager *files = NSFileManager.defaultManager;
        NSString *app = [root stringByAppendingPathComponent:@"Orchid é.app"], *in = [app stringByAppendingPathComponent:@"Contents"];
        [files createDirectoryAtPath:in withIntermediateDirectories:YES attributes:nil error:nil];
        NSDictionary *info = @{ @"CFBundleIdentifier": @"test.vein.orchid", @"CFBundleShortVersionString": @"1.2\tx\n3", @"CFBundleVersion": @"45", @"SUFeedURL": @"https://example.test/feed.xml",
            @"NSCameraUsageDescription": @"To see", @"NSNumberIsNoText": @4 };
        [info writeToFile:[in stringByAppendingPathComponent:@"Info.plist"] atomically:YES];
        NSString *facts = said(vein_app_facts(TEXT(app), 1, room, sizeof room));
        check("facts of an app are read", [facts containsString:@"id\ttest.vein.orchid\n"] && [facts containsString:@"build\t45\n"] && [facts containsString:@"feed\thttps://example.test/feed.xml\n"]);
        check("a tab in a value does not make a second value", [facts containsString:@"version\t1.2 x 3\n"]);
        check("what it may ask for is named", [facts containsString:@"ask\tNSCameraUsageDescription\n"]);
        check("a quick look leaves that out", ![said(vein_app_facts(TEXT(app), 0, room, sizeof room)) containsString:@"ask\t"]);
        check("a folder that is no app has no facts", vein_app_facts(TEXT(root), 1, room, sizeof room) == 0);
        check("too little room only tells the length", vein_app_facts(TEXT(app), 1, room, 3) > 3);
        check("an identifier nobody has is not known", vein_app_known(TEXT(@"test.vein.nobody.has.this"), NULL, 0) == 0);
        check("the file manager is known", vein_app_known(TEXT(@"com.apple.finder"), NULL, 0) == 1);
        check("but not when only that copy is asked about", vein_app_known(TEXT(@"com.apple.finder"), TEXT(@"/System/Library/CoreServices/Finder.app")) == 0);
        check("apps that run are listed", [said(vein_running_apps(room, sizeof room)) containsString:@"Finder.app\t"]);

        NSString *jobs = [root stringByAppendingPathComponent:@"Library/LaunchAgents"];
        [files createDirectoryAtPath:jobs withIntermediateDirectories:YES attributes:nil error:nil];
        [@{ @"Label": @"test.vein.job", @"ProgramArguments": @[ @"/bin/echo", @"x" ], @"RunAtLoad": @YES } writeToFile:[jobs stringByAppendingPathComponent:@"a.plist"] atomically:YES];
        [@{ @"Label": @"test.vein.wait", @"Program": @"/bin/cat" } writeToFile:[jobs stringByAppendingPathComponent:@"b.plist"] atomically:YES];
        [@"no plist" writeToFile:[jobs stringByAppendingPathComponent:@"c.plist"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
        // Neither a pipe nor something endless may hold it up.
        mkfifo([jobs stringByAppendingPathComponent:@"d.plist"].fileSystemRepresentation, 0600);
        symlink("/dev/zero", [jobs stringByAppendingPathComponent:@"e.plist"].fileSystemRepresentation);
        NSString *logins = said(vein_login_programs(TEXT(root), room, sizeof room));
        check("what starts at login is read", [logins containsString:@"0\t1\ttest.vein.job\t/bin/echo\t"] && [logins containsString:@"0\t0\ttest.vein.wait\t/bin/cat\t"] && ![logins containsString:@"c.plist"]);

        pid_t child = fork();
        if (child == 0) { execl("/bin/sleep", "sleep", "30", (char *)NULL); _exit(1); }
        usleep(200000);
        check("a number that belongs to another program now is left alone", vein_end_process((uint32_t)child, TEXT(@"/bin/cat"), 1) == 0 && kill(child, 0) == 0);
        check("the program is ended", vein_end_process((uint32_t)child, TEXT(@"/bin/sleep"), 1) == 1);
        int how = 0;
        waitpid(child, &how, 0);
        check("at once", WIFSIGNALED(how) && WTERMSIG(how) == SIGKILL);
        check("what is gone is gone", vein_end_process((uint32_t)child, TEXT(@"/bin/sleep"), 1) == 0);
        check("the first process and this one are never ended", vein_end_process(1, TEXT(@"/sbin/launchd"), 1) == -1 && vein_end_process((uint32_t)getpid(), TEXT(@"/x"), 1) == -1);

        NSString *target = [root stringByAppendingPathComponent:@"kept.txt"], *link = [root stringByAppendingPathComponent:@"link"];
        [@"x" writeToFile:target atomically:YES encoding:NSUTF8StringEncoding error:nil];
        [files createSymbolicLinkAtPath:link withDestinationPath:target error:nil];
        check("a link goes to the Trash without what it leads to", [said(vein_trash(TEXT(link), room, sizeof room)) hasPrefix:@"1\t"] && [files fileExistsAtPath:target]);
        NSString *answer = said(vein_trash(TEXT(app), room, sizeof room));
        NSString *there = answer.length > 2 ? [answer substringFromIndex:2] : @"";
        // Only the Trash of the disk of this test may be used.
        check("an app goes to the Trash and its place there is told", [answer hasPrefix:@"1\t"] && ![files fileExistsAtPath:app] && [files fileExistsAtPath:there] && [there containsString:@".Trashes"]);
        check("it can be put back from there", rename(there.fileSystemRepresentation, app.fileSystemRepresentation) == 0 && [files fileExistsAtPath:in]);
        check("what is not there is not trashed", [said(vein_trash(TEXT(@"/nothing/here"), room, sizeof room)) isEqualToString:@"0\t"]);
    }
    return bad;
}
