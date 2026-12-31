// Calls the readings that ship and checks them against what the system's own calls say. Changes nothing.
#include "../src/platform/mac/vein_mac.h"
#include <sys/sysctl.h>

uint64_t vein_monitor(uint32_t parts, uint8_t *out, uint64_t cap);
uint64_t vein_processes(uint8_t *out, uint64_t cap);
uint64_t vein_family_memory(uint32_t number);
void vein_post(uint32_t event) { (void)event; }

static int bad;
static void check(const char *what, BOOL ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) bad = 1; }

static NSString *read_all(uint32_t parts) {
    static uint8_t buffer[4194304];
    uint64_t size = parts ? vein_monitor(parts, buffer, sizeof buffer) : vein_processes(buffer, sizeof buffer);
    return size <= sizeof buffer ? [[NSString alloc] initWithBytes:buffer length:size encoding:NSUTF8StringEncoding] : nil;
}

static NSArray<NSArray<NSString *> *> *lines_of(NSString *text, NSString *kind) {
    NSMutableArray *found = [NSMutableArray array];
    for (NSString *line in [text componentsSeparatedByString:@"\n"]) {
        NSArray *parts = [line componentsSeparatedByString:@"\t"];
        if ([parts[0] isEqualToString:kind]) [found addObject:parts];
    }
    return found;
}

int main(int argc, char **argv) {
    @autoreleasepool {
        NSString *all = read_all(127), *processes = read_all(0);
        if (argc > 1 && !strcmp(argv[1], "--show")) { printf("%s\n%s", all.UTF8String, processes.UTF8String); return 0; }
        int cores = 0;
        size_t size = sizeof cores;
        sysctlbyname("hw.logicalcpu", &cores, &size, NULL, 0);
        check("every core is read", (int)lines_of(all, @"core").count == cores);
        BOOL sane = YES;
        for (NSArray<NSString *> *c in lines_of(all, @"core")) sane = sane && c[1].longLongValue > 0 && c[1].longLongValue <= c[2].longLongValue;
        check("no core was busier than its time", sane);
        NSArray<NSString *> *m = lines_of(all, @"memory").firstObject;
        check("memory adds up", m.count == 9 && (uint64_t)m[1].longLongValue == NSProcessInfo.processInfo.physicalMemory && m[2].longLongValue > 0 && m[2].longLongValue <= m[1].longLongValue);
        NSArray<NSString *> *d = lines_of(all, @"disk").firstObject;
        NSDictionary *root = [NSFileManager.defaultManager attributesOfFileSystemForPath:@"/" error:nil];
        check("the main disk comes first, with its size", d.count == 5 && [d[2] isEqualToString:@"/"] && d[3].longLongValue == [root[NSFileSystemSize] longLongValue] && llabs(d[4].longLongValue - [root[NSFileSystemFreeSize] longLongValue]) < 1000000000);
        BOOL counted = YES;
        for (NSArray<NSString *> *n in lines_of(all, @"network")) counted = counted && n.count == 5 && n[2].longLongValue < n[4].longLongValue && n[3].longLongValue < n[4].longLongValue;
        check("network counters stay under where they start again", counted);
        check("only what was asked for is read", lines_of(read_all(2), @"core").count == 0 && lines_of(read_all(2), @"memory").count == 1);
        NSArray<NSString *> *me = lines_of(processes, [NSString stringWithFormat:@"%d", getpid()]).firstObject;
        check("this program is in the list, with its use", me.count == 6 && me[2].longLongValue > 0 && me[3].longLongValue > 100000 && [me[4] hasSuffix:@"/monitor"]);
        // A child of its own that leads a group, with a child in it that holds 60 MB.
        int told[2]; char go = 0;
        pipe(told);
        pid_t leader = fork();
        if (leader == 0) {
            setpgid(0, 0);
            if (fork() == 0) { char *much = malloc(60 << 20); memset(much, 7, 60 << 20); write(told[1], much, 1); sleep(20); _exit(0); }
            sleep(20); _exit(0);
        }
        read(told[0], &go, 1);
        uint64_t both = vein_family_memory((uint32_t)leader);
        check("the memory of a program counts what it started", go == 7 && both > 60 << 20 && both < 200 << 20);
        killpg(leader, SIGKILL); waitpid(leader, NULL, 0); usleep(200000);
        check("one that is gone holds nothing", vein_family_memory((uint32_t)leader) == 0 && vein_family_memory(0) == 0);
        // A busy half second must come back as half a second of processor time, whatever the clock counts in.
        uint64_t until = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) + 500000000;
        while (clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) < until) {}
        NSArray<NSString *> *later = lines_of(read_all(0), me[0]).firstObject;
        long long spent = later[2].longLongValue - me[2].longLongValue;
        check("processor time is in nanoseconds", spent > 480000000 && spent < 700000000);
        check("a buffer that is too small is left alone", vein_monitor(127, (uint8_t[1]){0}, 1) > 1);
        // A right that is not given back would add up over days.
        mach_port_urefs_t before = 0, after = 0;
        mach_port_t host = mach_host_self();
        mach_port_get_refs(mach_task_self(), host, MACH_PORT_RIGHT_SEND, &before);
        for (int i = 0; i < 200; i++) vein_monitor(3, NULL, 0);
        mach_port_get_refs(mach_task_self(), host, MACH_PORT_RIGHT_SEND, &after);
        check("200 readings leave nothing behind", before == after);
        return bad;
    }
}
