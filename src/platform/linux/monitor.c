// What the computer is doing, as lines of text with tabs between the values. src/platform/mac/monitor.m describes the same lines.
// Everything is read from /proc and /sys, without a permission.
#include "vein_linux.h"
#include <ctype.h>
#include <dirent.h>
#include <limits.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

// scripts/test-monitor.sh puts made-up folders here.
#ifndef VEIN_ROOT
#define VEIN_ROOT ""
#endif

// The same bits as in src/monitor/sample.blood.
enum { CPU = 1, MEMORY = 2, GRAPHICS = 4, BATTERY = 8, STORAGE = 16, HEAT = 32, NETWORK = 64 };
enum { DISKS_MAX = 16, SENSORS_MAX = 24 };

// Counts what does not fit, so that the caller learns how much room is needed.
typedef struct { uint8_t *out; uint64_t cap, len; } Text;

static void add(Text *t, const char *format, ...) {
    char line[2 * PATH_MAX + 256];
    va_list values;
    va_start(values, format);
    int size = vsnprintf(line, sizeof line, format, values);
    va_end(values);
    if (size <= 0 || size >= (int)sizeof line) return;
    if (t->out && t->len + (uint64_t)size <= t->cap) memcpy(t->out + t->len, line, (size_t)size);
    t->len += (uint64_t)size;
}

static void plain(char *text) { for (; *text; text++) if ((unsigned char)*text < 32 || *text == 127) *text = ' '; }

static int read_text(const char *path, char *out, size_t cap) {
    FILE *file = fopen(path, "re");
    if (!file) return 0;
    size_t size = fread(out, 1, cap - 1, file);
    fclose(file);
    out[size] = 0;
    return size > 0;
}

// The first line of a small file in /sys.
static int read_word(const char *folder, const char *name, char *out, size_t cap) {
    char path[PATH_MAX];
    if (snprintf(path, sizeof path, "%s/%s", folder, name) >= (int)sizeof path || !read_text(path, out, cap)) return 0;
    out[strcspn(out, "\n")] = 0;
    plain(out);
    return out[0] != 0;
}

static long long read_number(const char *folder, const char *name, long long otherwise) {
    char word[64], *end;
    if (!read_word(folder, name, word, sizeof word)) return otherwise;
    long long n = strtoll(word, &end, 10);
    return end == word ? otherwise : n;
}

static uint64_t now_ns(void) {
    struct timespec t;
    return clock_gettime(CLOCK_MONOTONIC, &t) ? 0 : (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

static void add_processor(Text *t) {
    char line[512];
    FILE *file = fopen(VEIN_ROOT "/proc/stat", "re");
    while (file && fgets(line, sizeof line, file)) {
        unsigned long long user, nice, kernel, idle, wait = 0, irq = 0, soft = 0, steal = 0;
        if (strncmp(line, "cpu", 3) || !isdigit((unsigned char)line[3])) continue;
        if (sscanf(line + 3, "%*u %llu %llu %llu %llu %llu %llu %llu %llu", &user, &nice, &kernel, &idle, &wait, &irq, &soft, &steal) < 4) continue;
        unsigned long long busy = user + nice + kernel + irq + soft + steal;
        add(t, "core\t%llu\t%llu\n", busy, busy + idle + wait);
    }
    if (file) fclose(file);
    double load, up;
    if (read_text(VEIN_ROOT "/proc/loadavg", line, sizeof line) && sscanf(line, "%lf", &load) == 1) add(t, "load\t%.2f\n", load);
    if (read_text(VEIN_ROOT "/proc/uptime", line, sizeof line) && sscanf(line, "%lf", &up) == 1) add(t, "up\t%.0f\n", up);
}

static void add_memory(Text *t) {
    char line[256], name[64];
    unsigned long long value, total = 0, room = 0, apps = 0, cached = 0, swap = 0, swap_free = 0;
    FILE *file = fopen(VEIN_ROOT "/proc/meminfo", "re");
    if (!file) return;
    while (fgets(line, sizeof line, file)) {
        if (sscanf(line, "%63[^:]: %llu", name, &value) != 2) continue;
        value *= 1024;
        if (!strcmp(name, "MemTotal")) total = value;
        else if (!strcmp(name, "MemAvailable")) room = value;
        else if (!strcmp(name, "AnonPages")) apps = value;
        else if (!strcmp(name, "Cached")) cached = value;
        else if (!strcmp(name, "SwapTotal")) swap = value;
        else if (!strcmp(name, "SwapFree")) swap_free = value;
    }
    fclose(file);
    if (total == 0 || room > total) return;
    add(t, "memory\t%llu\t%llu\t%llu\t0\t0\t%llu\t%llu\t0\n", total, total - room, apps, cached, swap > swap_free ? swap - swap_free : 0);
}

// Calls `each` with every entry of a folder in /sys, in no particular order.
static void every_entry(Text *t, const char *folder, void (*each)(Text *, const char *path, const char *name)) {
    DIR *all = opendir(folder);
    struct dirent *entry;
    while (all && (entry = readdir(all))) {
        char path[PATH_MAX];
        if (entry->d_name[0] != '.' && snprintf(path, sizeof path, "%s/%s", folder, entry->d_name) < (int)sizeof path) each(t, path, entry->d_name);
    }
    if (all) closedir(all);
}

// Only AMD's driver says how busy the card is in a file. Others need a library of the maker.
static void add_card(Text *t, const char *path, const char *name) {
    char device[PATH_MAX];
    if (strncmp(name, "card", 4) || strchr(name, '-') || snprintf(device, sizeof device, "%s/device", path) >= (int)sizeof device) return;
    long long busy = read_number(device, "gpu_busy_percent", -1);
    if (busy >= 0 && busy <= 100) add(t, "graphics\tGraphics\t%lld\t%lld\n", busy, read_number(device, "mem_info_vram_used", 0));
}

// Some laptops have two batteries. Together they are one to the person who carries them.
static struct { long long count, weight, charged, design, holds, cycles, power; int used, charging; } packs;

static void add_pack(Text *t, const char *path, const char *name) {
    (void)t;
    (void)name;
    char word[32];
    if (!read_word(path, "type", word, sizeof word) || strcmp(word, "Battery")) return;
    // The battery of a mouse or keyboard is not this computer's.
    if (read_word(path, "scope", word, sizeof word) && !strcmp(word, "Device")) return;
    long long level = read_number(path, "capacity", -1);
    if (level < 0 || level > 100) return;
    int known = read_word(path, "status", word, sizeof word);
    long long design = read_number(path, "energy_full_design", read_number(path, "charge_full_design", 0));
    long long holds = read_number(path, "energy_full", read_number(path, "charge_full", 0)), most = 1000000000000ll;
    if (design < 0 || design > most) design = 0;
    if (holds < 0 || holds > most) holds = 0;
    long long cycles = read_number(path, "cycle_count", -1), power = read_number(path, "power_now", -1), weight = holds > 0 ? holds : 1;
    packs.count++;
    packs.weight += weight;
    packs.charged += level * weight;
    packs.design += design;
    packs.holds += holds;
    if (cycles > packs.cycles) packs.cycles = cycles;
    if (power >= 0 && power <= most) packs.power = (packs.power < 0 ? 0 : packs.power) + power;
    packs.used |= !known || !strcmp(word, "Discharging");
    packs.charging |= known && !strcmp(word, "Charging");
}

static void add_battery(Text *t) {
    memset(&packs, 0, sizeof packs);
    packs.cycles = packs.power = -1;
    every_entry(t, VEIN_ROOT "/sys/class/power_supply", add_pack);
    if (packs.count == 0) return;
    long long health = packs.design > 0 && packs.holds > 0 ? (packs.holds * 100 + packs.design / 2) / packs.design : -1;
    add(t, "battery\t%lld\t%d\t%lld\t%lld\t-1\t%lld\n", packs.charged / packs.weight, packs.used ? 0 : packs.charging ? 1 : 2, packs.cycles, health > 100 ? 100 : health, packs.power >= 0 ? packs.power / 1000 : -1);
}

static void add_zone(Text *t, const char *path, const char *name) {
    static int shown;
    char kind[64];
    if (!t) { shown = 0; return; }
    if (strncmp(name, "thermal_zone", 12) || shown >= SENSORS_MAX || !read_word(path, "type", kind, sizeof kind)) return;
    long long warm = read_number(path, "temp", 0);
    if (warm > 0 && warm < 150000) { add(t, "warm\t%s\t%lld\n", kind, warm / 10); shown++; }
}

// /proc/mounts writes a space as \040.
static void unescape(char *text) {
    char *to = text;
    for (char *from = text; *from; to++) {
        if (from[0] == '\\' && isdigit((unsigned char)from[1]) && isdigit((unsigned char)from[2]) && isdigit((unsigned char)from[3])) {
            *to = (char)((from[1] - '0') * 64 + (from[2] - '0') * 8 + (from[3] - '0'));
            from += 4;
        } else { *to = *from++; }
    }
    *to = 0;
}

// Only real disks, and each once. Asking a network folder could wait forever for a server that is gone.
static void add_storage(Text *t) {
    char line[2 * PATH_MAX], seen[DISKS_MAX][256];
    int shown = 0;
    FILE *file = fopen(VEIN_ROOT "/proc/mounts", "re");
    if (!file) return;
    while (shown < DISKS_MAX && fgets(line, sizeof line, file)) {
        char *rest = NULL, *disk = strtok_r(line, " ", &rest), *path = strtok_r(NULL, " ", &rest);
        if (!disk || !path || strncmp(disk, "/dev/", 5) || !strncmp(disk, "/dev/loop", 9) || !strncmp(path, "/boot", 5) || strlen(disk) >= sizeof seen[0]) continue;
        int again = 0;
        for (int i = 0; i < shown; i++) again = again || !strcmp(seen[i], disk);
        if (again) continue;
        unescape(path);
        struct statvfs now;
        if (statvfs(path, &now) || now.f_blocks == 0) continue;
        strcpy(seen[shown++], disk);
        plain(path);
        const char *name = strrchr(path, '/');
        add(t, "disk\t%s\t%s\t%llu\t%llu\n", name && name[1] ? name + 1 : "System", path, (unsigned long long)now.f_blocks * now.f_frsize, (unsigned long long)now.f_bavail * now.f_frsize);
    }
    fclose(file);
}

// Only cables, Wi-Fi and mobile connections. Tunnels and bridges would count the same bytes twice.
static void add_network(Text *t) {
    char line[512];
    FILE *file = fopen(VEIN_ROOT "/proc/net/dev", "re");
    while (file && fgets(line, sizeof line, file)) {
        char *colon = strchr(line, ':'), *name = line + strspn(line, " ");
        unsigned long long in, sent;
        if (!colon) continue;
        *colon = 0;
        if (strncmp(name, "en", 2) && strncmp(name, "eth", 3) && strncmp(name, "wl", 2) && strncmp(name, "ww", 2)) continue;
        if (sscanf(colon + 1, "%llu %*u %*u %*u %*u %*u %*u %*u %llu", &in, &sent) == 2 && (in || sent)) add(t, "network\t%s\t%llu\t%llu\t0\n", name, in, sent);
    }
    if (file) fclose(file);
}

uint64_t vein_monitor(uint32_t parts, uint8_t *out, uint64_t cap) {
    Text t = {out, cap, 0};
    add(&t, "time\t%llu\n", (unsigned long long)now_ns());
    if (parts & CPU) add_processor(&t);
    if (parts & MEMORY) add_memory(&t);
    if (parts & GRAPHICS) every_entry(&t, VEIN_ROOT "/sys/class/drm", add_card);
    if (parts & BATTERY) add_battery(&t);
    if (parts & STORAGE) add_storage(&t);
    if (parts & HEAT) { add_zone(NULL, "", ""); every_entry(&t, VEIN_ROOT "/sys/class/thermal", add_zone); }
    if (parts & NETWORK) add_network(&t);
    return t.len;
}

static void add_process(Text *t, const char *folder, const char *pid) {
    static long ticks, page;
    if (!ticks) { ticks = sysconf(_SC_CLK_TCK); page = sysconf(_SC_PAGESIZE); }
    for (const char *c = pid; *c; c++) if (!isdigit((unsigned char)*c)) return;
    char file[PATH_MAX], stat[1024], path[PATH_MAX] = "", name[64];
    if (snprintf(file, sizeof file, "%s/stat", folder) >= (int)sizeof file || !read_text(file, stat, sizeof stat)) return;
    // The name stands in brackets and may hold brackets and spaces itself, so its end is the last one.
    char *open = strchr(stat, '('), *close = strrchr(stat, ')');
    unsigned long long user, kernel, start;
    long long pages;
    if (!open || !close || close < open) return;
    if (sscanf(close + 1, " %*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu %*d %*d %*d %*d %*d %*d %llu %*u %lld", &user, &kernel, &start, &pages) != 4) return;
    snprintf(name, sizeof name, "%.*s", (int)(close - open - 1), open + 1);
    if (snprintf(file, sizeof file, "%s/exe", folder) < (int)sizeof file) {
        ssize_t size = readlink(file, path, sizeof path - 1);
        path[size > 0 ? size : 0] = 0;
    }
    // Threads of the system itself have no program and no memory.
    if (!path[0] && pages <= 0) return;
    vein_plain_program(path);
    plain(path);
    plain(name);
    add(t, "%s\t%llu\t%llu\t%lld\t%s\t%s\n", pid, start, (user + kernel) * (1000000000ull / (unsigned long long)ticks), pages * page, path, name);
}

uint64_t vein_processes(uint8_t *out, uint64_t cap) {
    Text t = {out, cap, 0};
    add(&t, "time\t%llu\n", (unsigned long long)now_ns());
    every_entry(&t, VEIN_ROOT "/proc", add_process);
    return t.len;
}

static long long g_group, g_group_pages;

static void add_member(Text *t, const char *folder, const char *pid) {
    (void)t;
    char file[PATH_MAX], stat[1024];
    long long group, pages;
    if (!isdigit((unsigned char)*pid) || snprintf(file, sizeof file, "%s/stat", folder) >= (int)sizeof file || !read_text(file, stat, sizeof stat)) return;
    char *close = strrchr(stat, ')');
    if (close && sscanf(close + 1, " %*c %*d %lld %*d %*d %*d %*u %*u %*u %*u %*u %*u %*u %*d %*d %*d %*d %*d %*d %*u %*u %lld", &group, &pages) == 2 && group == g_group && pages > 0) g_group_pages += pages;
}

// What Vein starts leads a group of its own, and what it starts itself stays in that group. Asked by one thread at a time, because the walk has no place for more.
uint64_t vein_family_memory(uint32_t number) {
    static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
    Text t = {NULL, 0, 0};
    if (number == 0) return 0;
    pthread_mutex_lock(&one);
    g_group = number;
    g_group_pages = 0;
    every_entry(&t, VEIN_ROOT "/proc", add_member);
    uint64_t sum = (uint64_t)g_group_pages * (uint64_t)sysconf(_SC_PAGESIZE);
    pthread_mutex_unlock(&one);
    return sum;
}
