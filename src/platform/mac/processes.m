// Every running process, one on each line: number, start, processor time in nanoseconds, memory, path and name, with tabs between.
// The system tells the use of the user's own processes only. For the others time and memory are -1.
#import "vein_mac.h"
#include <libproc.h>
#include <mach/mach_time.h>
#include <sys/resource.h>
#include <time.h>

enum { PROCESSES_MAX = 8192, LINE_MAX_BYTES = 2 * MAXPATHLEN + 128 };

// A path may hold any byte. A tab or line break would end the value too early.
static void plain(char *text) { for (; *text; text++) if ((unsigned char)*text < 32 || *text == 127) *text = ' '; }

uint64_t vein_processes(uint8_t *out, uint64_t cap) {
    @autoreleasepool {
        static mach_timebase_info_data_t base;
        if (base.denom == 0) mach_timebase_info(&base);
        pid_t *all = calloc(PROCESSES_MAX, sizeof *all);
        if (!all) return 0;
        int count = proc_listallpids(all, PROCESSES_MAX * sizeof *all);
        NSMutableData *text = [NSMutableData dataWithCapacity:131072];
        char line[LINE_MAX_BYTES];
        int size = snprintf(line, sizeof line, "time\t%llu\n", clock_gettime_nsec_np(CLOCK_UPTIME_RAW));
        [text appendBytes:line length:(NSUInteger)size];
        for (int i = 0; i < count && i < PROCESSES_MAX; i++) {
            struct proc_bsdshortinfo info;
            // One that has just ended has nothing to tell.
            if (all[i] < 0 || proc_pidinfo(all[i], PROC_PIDT_SHORTBSDINFO, 0, &info, sizeof info) != sizeof info) continue;
            char path[PROC_PIDPATHINFO_MAXSIZE] = "", name[sizeof info.pbsi_comm + 1] = "";
            if (proc_pidpath(all[i], path, sizeof path) <= 0) path[0] = 0;
            memcpy(name, info.pbsi_comm, sizeof info.pbsi_comm);
            plain(path);
            plain(name);
            long long used = -1, memory = -1;
            uint64_t start = 0;
            struct rusage_info_v4 use;
            if (proc_pid_rusage(all[i], RUSAGE_INFO_V4, (rusage_info_t *)&use) == 0) {
                // Counted in ticks of the processor's clock, which are not nanoseconds on Apple silicon.
                used = (long long)((double)(use.ri_user_time + use.ri_system_time) * base.numer / base.denom);
                memory = (long long)use.ri_phys_footprint;
                start = use.ri_proc_start_abstime;
            }
            size = snprintf(line, sizeof line, "%d\t%llu\t%lld\t%lld\t%s\t%s\n", all[i], start, used, memory, path, name);
            if (size > 0 && size < (int)sizeof line) [text appendBytes:line length:(NSUInteger)size];
        }
        free(all);
        if (out && text.length <= cap) memcpy(out, text.bytes, text.length);
        return text.length;
    }
}

// What Vein starts leads a group of its own, and what it starts itself stays in that group.
uint64_t vein_family_memory(uint32_t number) {
    pid_t all[1024];
    if (number == 0 || number > INT32_MAX) return 0;
    int count = proc_listpgrppids((pid_t)number, all, sizeof all);
    uint64_t sum = 0;
    for (int i = 0; i < count && i < 1024; i++) {
        struct rusage_info_v4 use;
        if (proc_pid_rusage(all[i], RUSAGE_INFO_V4, (rusage_info_t *)&use) == 0) sum += use.ri_phys_footprint;
    }
    return sum;
}
