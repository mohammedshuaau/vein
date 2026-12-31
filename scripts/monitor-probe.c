// Runs the Linux readings on the folders that scripts/test-monitor.sh makes, and prints them. Works on any POSIX system.
#include "../src/platform/linux/monitor.c"

int main(void) {
    static uint8_t out[1 << 20];
    uint64_t size = vein_monitor(127, out, sizeof out);
    fwrite(out, 1, size, stdout);
    size = vein_processes(out, sizeof out);
    fwrite(out, 1, size, stdout);
    printf("family\t%llu\t%llu\n", (unsigned long long)vein_family_memory(42), (unsigned long long)vein_family_memory(9));
    return vein_monitor(127, out, 4) > 4 ? 0 : 1;
}
