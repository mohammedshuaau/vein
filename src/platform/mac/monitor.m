// What the computer is doing, as lines of text with tabs between the values. Counters are given as they are; src/monitor/meter.blood
// makes speeds and shares of them. Everything comes from public calls that need no permission.
#import "vein_mac.h"
#import <IOKit/IOKitLib.h>
#import <IOKit/ps/IOPSKeys.h>
#import <IOKit/ps/IOPowerSources.h>
#include <mach/mach.h>
#include <net/if.h>
#include <net/if_dl.h>
#include <net/if_types.h>
#include <net/route.h>
#include <sys/mount.h>
#include <sys/sysctl.h>
#include <time.h>

// The same bits as in src/monitor/sample.blood.
enum { CPU = 1, MEMORY = 2, GRAPHICS = 4, BATTERY = 8, STORAGE = 16, HEAT = 32, NETWORK = 64 };
enum { DISKS_MAX = 16, INTERFACES_MAX = 262144 };

static NSString *one_line(NSString *text) {
    return [[text componentsSeparatedByCharactersInSet:NSCharacterSet.controlCharacterSet] componentsJoinedByString:@" "];
}

// Asking for the host gives a right that has to be given back.
static void add_processor(NSMutableString *out) {
    mach_port_t host = mach_host_self();
    natural_t cores = 0;
    processor_info_array_t info = NULL;
    mach_msg_type_number_t count = 0;
    if (host_processor_info(host, PROCESSOR_CPU_LOAD_INFO, &cores, &info, &count) == KERN_SUCCESS) {
        processor_cpu_load_info_t load = (processor_cpu_load_info_t)info;
        for (natural_t i = 0; i < cores; i++) {
            uint64_t busy = (uint64_t)load[i].cpu_ticks[CPU_STATE_USER] + load[i].cpu_ticks[CPU_STATE_SYSTEM] + load[i].cpu_ticks[CPU_STATE_NICE];
            [out appendFormat:@"core\t%llu\t%llu\n", busy, busy + load[i].cpu_ticks[CPU_STATE_IDLE]];
        }
        vm_deallocate(mach_task_self(), (vm_address_t)info, count * sizeof(integer_t));
    }
    mach_port_deallocate(mach_task_self(), host);
    double load[1];
    if (getloadavg(load, 1) == 1) [out appendFormat:@"load\t%.2f\n", load[0]];
    [out appendFormat:@"up\t%llu\n", clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / NSEC_PER_SEC];
}

// "Used" is what Activity Monitor calls it: what apps hold, what the system keeps in place, and what is compressed.
static void add_memory(NSMutableString *out) {
    mach_port_t host = mach_host_self();
    vm_statistics64_data_t vm;
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    kern_return_t got = host_statistics64(host, HOST_VM_INFO64, (host_info64_t)&vm, &count);
    mach_port_deallocate(mach_task_self(), host);
    if (got != KERN_SUCCESS) return;
    uint64_t page = vm_kernel_page_size, total = NSProcessInfo.processInfo.physicalMemory;
    uint64_t purgeable = MIN(vm.purgeable_count, vm.internal_page_count);
    uint64_t apps = (vm.internal_page_count - purgeable) * page, wired = vm.wire_count * page, compressed = vm.compressor_page_count * page;
    uint64_t cached = (vm.external_page_count + purgeable) * page;
    struct xsw_usage swap = {0};
    size_t size = sizeof swap;
    if (sysctlbyname("vm.swapusage", &swap, &size, NULL, 0)) swap.xsu_used = 0;
    int pressure = 0;
    size = sizeof pressure;
    if (sysctlbyname("kern.memorystatus_vm_pressure_level", &pressure, &size, NULL, 0)) pressure = 0;
    [out appendFormat:@"memory\t%llu\t%llu\t%llu\t%llu\t%llu\t%llu\t%llu\t%d\n", total, MIN(total, apps + wired + compressed), apps, wired, compressed, cached, swap.xsu_used, pressure];
}

static void add_graphics(NSMutableString *out) {
    io_iterator_t found = 0;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IOAccelerator"), &found) != KERN_SUCCESS) return;
    io_object_t card;
    while ((card = IOIteratorNext(found))) {
        NSDictionary *use = CFBridgingRelease(IORegistryEntryCreateCFProperty(card, CFSTR("PerformanceStatistics"), kCFAllocatorDefault, 0));
        id model = CFBridgingRelease(IORegistryEntrySearchCFProperty(card, kIOServicePlane, CFSTR("model"), kCFAllocatorDefault, kIORegistryIterateRecursively | kIORegistryIterateParents));
        IOObjectRelease(card);
        if (![use isKindOfClass:NSDictionary.class]) continue;
        NSNumber *busy = use[@"Device Utilization %"], *memory = use[@"In use system memory"] ?: use[@"vramUsedBytes"];
        if (![busy isKindOfClass:NSNumber.class]) continue;
        // Some Macs give the name as bytes that end in a zero.
        if ([model isKindOfClass:NSData.class]) model = [[NSString alloc] initWithData:model encoding:NSUTF8StringEncoding];
        NSString *name = [model isKindOfClass:NSString.class] ? [model stringByTrimmingCharactersInSet:NSCharacterSet.controlCharacterSet] : @"Graphics";
        [out appendFormat:@"graphics\t%@\t%d\t%llu\n", one_line(name), busy.intValue, [memory isKindOfClass:NSNumber.class] ? memory.unsignedLongLongValue : 0];
    }
    IOObjectRelease(found);
}

static long long whole(NSDictionary *from, NSString *key, long long otherwise) {
    NSNumber *n = from[key];
    return [n isKindOfClass:NSNumber.class] ? n.longLongValue : otherwise;
}

static void add_battery(NSMutableString *out, BOOL heat) {
    CFTypeRef snapshot = IOPSCopyPowerSourcesInfo();
    if (!snapshot) return;
    for (id item in CFBridgingRelease(IOPSCopyPowerSourcesList(snapshot))) {
        NSDictionary *source = (__bridge NSDictionary *)IOPSGetPowerSourceDescription(snapshot, (__bridge CFTypeRef)item);
        if (![source[@kIOPSTypeKey] isEqual:@kIOPSInternalBatteryType]) continue;
        long long most = whole(source, @kIOPSMaxCapacityKey, 0), now = whole(source, @kIOPSCurrentCapacityKey, -1);
        if (most <= 0 || now < 0 || now > most) continue;
        BOOL charging = [source[@kIOPSIsChargingKey] boolValue], plugged = [source[@kIOPSPowerSourceStateKey] isEqual:@kIOPSACPowerValue];
        long long minutes = whole(source, charging ? @kIOPSTimeToFullChargeKey : @kIOPSTimeToEmptyKey, -1);
        if (plugged && !charging) minutes = -1;
        // The registry knows what the public list leaves out: wear, cycles, power and warmth.
        CFMutableDictionaryRef all = NULL;
        io_service_t pack = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("AppleSmartBattery"));
        if (pack) { IORegistryEntryCreateCFProperties(pack, &all, kCFAllocatorDefault, 0); IOObjectRelease(pack); }
        NSDictionary *more = CFBridgingRelease(all);
        long long design = whole(more, @"DesignCapacity", 0), holds = whole(more, @"NominalChargeCapacity", whole(more, @"AppleRawMaxCapacity", 0));
        long long health = design > 0 && holds > 0 ? MIN(100, (holds * 100 + design / 2) / design) : -1;
        long long current = whole(more, @"Amperage", 0), volts = whole(more, @"Voltage", 0), warm = whole(more, @"Temperature", 0);
        [out appendFormat:@"battery\t%lld\t%d\t%lld\t%lld\t%lld\t%lld\n", now * 100 / most, charging ? 1 : plugged ? 2 : 0,
            whole(more, @"CycleCount", -1), health, minutes > 0 ? minutes : -1, llabs(current) < 100000 && volts > 0 && volts < 100000 ? llabs(current) * volts / 1000 : -1];
        if (heat && warm > 0 && warm < 15000) [out appendFormat:@"warm\tBattery\t%lld\n", warm];
        break;
    }
    CFRelease(snapshot);
}

// MNT_NOWAIT never waits for a server that is gone. Only disks of this computer that people see are asked again for fresh numbers.
static void add_storage(NSMutableString *out) {
    struct statfs all[64];
    int found = getfsstat(all, sizeof all, MNT_NOWAIT), shown = 0;
    for (int i = 0; i < found && shown < DISKS_MAX; i++) {
        BOOL first = !strcmp(all[i].f_mntonname, "/");
        if (!(all[i].f_flags & MNT_LOCAL) || (all[i].f_flags & MNT_DONTBROWSE) || (!first && strncmp(all[i].f_mntonname, "/Volumes/", 9))) continue;
        struct statfs now;
        if (statfs(all[i].f_mntonname, &now) || now.f_blocks == 0) continue;
        NSString *path = [NSFileManager.defaultManager stringWithFileSystemRepresentation:now.f_mntonname length:strlen(now.f_mntonname)];
        NSString *name = nil;
        [[NSURL fileURLWithPath:path isDirectory:YES] getResourceValue:&name forKey:NSURLVolumeNameKey error:nil];
        [out appendFormat:@"disk\t%@\t%@\t%llu\t%llu\n", one_line(name ?: path.lastPathComponent), one_line(path), (uint64_t)now.f_blocks * now.f_bsize, (uint64_t)now.f_bavail * now.f_bsize];
        shown++;
    }
}

// Only cables, Wi-Fi and mobile connections. Tunnels and bridges would count the same bytes twice. The system gives ordinary programs
// only the lower 32 bits of these counters, so the last value says where each starts again.
static void add_network(NSMutableString *out) {
    int ask[] = {CTL_NET, PF_ROUTE, 0, 0, NET_RT_IFLIST2, 0};
    size_t size = 0;
    if (sysctl(ask, 6, NULL, &size, NULL, 0) || size == 0 || size > INTERFACES_MAX) return;
    size += 4096;
    char *list = malloc(size);
    if (!list) return;
    if (sysctl(ask, 6, list, &size, NULL, 0)) { free(list); return; }
    for (char *at = list; at + sizeof(struct if_msghdr) <= list + size;) {
        struct if_msghdr *head = (struct if_msghdr *)at;
        if (head->ifm_msglen == 0) break;
        if (head->ifm_type == RTM_IFINFO2 && at + sizeof(struct if_msghdr2) <= list + size) {
            struct if_msghdr2 *link = (struct if_msghdr2 *)at;
            char name[IFNAMSIZ];
            if (if_indextoname(link->ifm_index, name) && (!strncmp(name, "en", 2) || !strncmp(name, "pdp_ip", 6) || !strncmp(name, "ppp", 3))) {
                uint64_t in = link->ifm_data.ifi_ibytes, sent = link->ifm_data.ifi_obytes;
                if (in || sent) [out appendFormat:@"network\t%s\t%llu\t%llu\t4294967296\n", name, in, sent];
            }
        }
        at += head->ifm_msglen;
    }
    free(list);
}

uint64_t vein_monitor(uint32_t parts, uint8_t *out, uint64_t cap) {
    @autoreleasepool {
        // This clock stands still during sleep, as the counters do.
        NSMutableString *text = [NSMutableString stringWithFormat:@"time\t%llu\n", clock_gettime_nsec_np(CLOCK_UPTIME_RAW)];
        if (parts & CPU) add_processor(text);
        if (parts & MEMORY) add_memory(text);
        if (parts & GRAPHICS) add_graphics(text);
        if (parts & (BATTERY | HEAT)) add_battery(text, (parts & HEAT) != 0);
        if (parts & STORAGE) add_storage(text);
        if (parts & HEAT) [text appendFormat:@"heat\t%ld\n", (long)NSProcessInfo.processInfo.thermalState + 1];
        if (parts & NETWORK) add_network(text);
        NSData *bytes = [text dataUsingEncoding:NSUTF8StringEncoding];
        if (out && bytes.length <= cap) memcpy(out, bytes.bytes, bytes.length);
        return bytes.length;
    }
}
