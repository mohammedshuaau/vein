// What the computer is doing, as lines of text with tabs between the values. src/platform/mac/monitor.m describes the same lines.
// Windows has no plain call for the graphics card, temperatures or the wear of the battery, so those lines are left out.
#include "vein_win.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <psapi.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tlhelp32.h>
#include <wctype.h>

// The same bits as in src/monitor/sample.blood.
enum { CPU = 1, MEMORY = 2, GRAPHICS = 4, BATTERY = 8, STORAGE = 16, HEAT = 32, NETWORK = 64 };
enum { CORES_MAX = 256, PATH_BYTES = 4096 };

// Counts what does not fit, so that the caller learns how much room is needed.
typedef struct { uint8_t *out; uint64_t cap, len; } Text;

static void add(Text *t, const char *format, ...) {
    char line[PATH_BYTES + 1024];
    va_list values;
    va_start(values, format);
    int size = vsnprintf(line, sizeof line, format, values);
    va_end(values);
    if (size <= 0 || size >= (int)sizeof line) return;
    if (t->out && t->len + (uint64_t)size <= t->cap) memcpy(t->out + t->len, line, (size_t)size);
    t->len += (uint64_t)size;
}

static void to_utf8(const WCHAR *from, char *out, int cap) {
    if (WideCharToMultiByte(CP_UTF8, 0, from, -1, out, cap, NULL, NULL) <= 0) out[0] = 0;
    for (; *out; out++) if ((unsigned char)*out < 32 || *out == 127) *out = ' ';
}

static uint64_t number(FILETIME t) { return ((uint64_t)t.dwHighDateTime << 32) | t.dwLowDateTime; }

static uint64_t now_ns(void) {
    ULONGLONG t = 0;
    return QueryUnbiasedInterruptTime(&t) ? (uint64_t)t * 100 : (uint64_t)GetTickCount64() * 1000000;
}

typedef struct { LARGE_INTEGER idle, kernel, user, reserved[2]; ULONG more; } CoreTimes;
typedef LONG(NTAPI *AskSystem)(ULONG, PVOID, ULONG, PULONG);

// Each core on its own is only in ntdll. Without it the whole counts as one core.
static void add_processor(Text *t) {
    CoreTimes *all = calloc(CORES_MAX, sizeof *all);
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    AskSystem ask = nt ? (AskSystem)(void *)GetProcAddress(nt, "NtQuerySystemInformation") : NULL;
    ULONG size = 0;
    FILETIME idle, kernel, user;
    // Kernel time has idle time inside.
    if (all && ask && ask(8, all, CORES_MAX * sizeof *all, &size) >= 0 && size >= sizeof *all) {
        for (ULONG i = 0; i < size / sizeof *all; i++) {
            uint64_t whole = (uint64_t)(all[i].kernel.QuadPart + all[i].user.QuadPart), rest = (uint64_t)all[i].idle.QuadPart;
            add(t, "core\t%llu\t%llu\n", (unsigned long long)(whole > rest ? whole - rest : 0), (unsigned long long)whole);
        }
    } else if (GetSystemTimes(&idle, &kernel, &user)) {
        uint64_t whole = number(kernel) + number(user), rest = number(idle);
        add(t, "core\t%llu\t%llu\n", (unsigned long long)(whole > rest ? whole - rest : 0), (unsigned long long)whole);
    }
    free(all);
    add(t, "up\t%llu\n", (unsigned long long)(GetTickCount64() / 1000));
}

static void add_memory(Text *t) {
    MEMORYSTATUSEX m = {.dwLength = sizeof m};
    PERFORMANCE_INFORMATION p = {.cb = sizeof p};
    if (!GlobalMemoryStatusEx(&m)) return;
    uint64_t cached = GetPerformanceInfo(&p, sizeof p) ? (uint64_t)p.SystemCache * p.PageSize : 0;
    add(t, "memory\t%llu\t%llu\t0\t0\t0\t%llu\t0\t0\n", (unsigned long long)m.ullTotalPhys, (unsigned long long)(m.ullTotalPhys - m.ullAvailPhys), (unsigned long long)cached);
}

static void add_battery(Text *t) {
    SYSTEM_POWER_STATUS s;
    if (!GetSystemPowerStatus(&s) || (s.BatteryFlag & 128) || s.BatteryLifePercent > 100) return;
    int charging = s.BatteryFlag != 255 && (s.BatteryFlag & 8), plugged = s.ACLineStatus == 1;
    long minutes = plugged || s.BatteryLifeTime == (DWORD)-1 ? -1 : (long)(s.BatteryLifeTime / 60);
    add(t, "battery\t%d\t%d\t-1\t-1\t%ld\t-1\n", s.BatteryLifePercent, charging ? 1 : plugged ? 2 : 0, minutes);
}

// Only fixed and removable disks. Asking a network drive could wait for a server that is gone.
static void add_storage(Text *t) {
    WCHAR root[] = L"A:\\", windows[MAX_PATH] = L"C:\\", label[MAX_PATH + 1];
    GetWindowsDirectoryW(windows, MAX_PATH);
    UINT before = SetErrorMode(SEM_FAILCRITICALERRORS);
    // The disk with Windows comes first.
    for (int turn = 0; turn < 2; turn++) {
        for (int i = 0; i < 26; i++) {
            root[0] = (WCHAR)(L'A' + i);
            if (!(GetLogicalDrives() & (1u << i)) || (root[0] == towupper(windows[0])) != (turn == 0)) continue;
            UINT kind = GetDriveTypeW(root);
            ULARGE_INTEGER room, total;
            if ((kind != DRIVE_FIXED && kind != DRIVE_REMOVABLE) || !GetDiskFreeSpaceExW(root, &room, &total, NULL) || total.QuadPart == 0) continue;
            char name[1024] = "", path[16];
            if (GetVolumeInformationW(root, label, MAX_PATH + 1, NULL, NULL, NULL, NULL, 0)) to_utf8(label, name, sizeof name);
            to_utf8(root, path, sizeof path);
            add(t, "disk\t%s\t%s\t%llu\t%llu\n", name[0] ? name : path, path, (unsigned long long)total.QuadPart, (unsigned long long)room.QuadPart);
        }
    }
    SetErrorMode(before);
}

// Only real adapters. Filters, tunnels and bridges would count the same bytes twice.
static void add_network(Text *t) {
    MIB_IF_TABLE2 *all = NULL;
    if (GetIfTable2(&all) != NO_ERROR || !all) return;
    for (ULONG i = 0; i < all->NumEntries; i++) {
        MIB_IF_ROW2 *row = &all->Table[i];
        if (!row->InterfaceAndOperStatusFlags.HardwareInterface || row->InterfaceAndOperStatusFlags.FilterInterface || (row->InOctets == 0 && row->OutOctets == 0)) continue;
        char name[1024];
        to_utf8(row->Alias, name, sizeof name);
        add(t, "network\t%s\t%llu\t%llu\t0\n", name, (unsigned long long)row->InOctets, (unsigned long long)row->OutOctets);
    }
    FreeMibTable(all);
}

uint64_t vein_monitor(uint32_t parts, uint8_t *out, uint64_t cap) {
    Text t = {out, cap, 0};
    add(&t, "time\t%llu\n", (unsigned long long)now_ns());
    if (parts & CPU) add_processor(&t);
    if (parts & MEMORY) add_memory(&t);
    if (parts & BATTERY) add_battery(&t);
    if (parts & STORAGE) add_storage(&t);
    if (parts & NETWORK) add_network(&t);
    return t.len;
}

uint64_t vein_processes(uint8_t *out, uint64_t cap) {
    Text t = {out, cap, 0};
    add(&t, "time\t%llu\n", (unsigned long long)now_ns());
    HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE) return t.len;
    PROCESSENTRY32W entry = {.dwSize = sizeof entry};
    for (BOOL more = Process32FirstW(all, &entry); more; more = Process32NextW(all, &entry)) {
        // Number 0 is the time in which nothing runs.
        if (entry.th32ProcessID == 0) continue;
        char name[1024], path[PATH_BYTES] = "";
        WCHAR wide[1024];
        DWORD length = 1024;
        long long used = -1, memory = -1;
        uint64_t start = 0;
        to_utf8(entry.szExeFile, name, sizeof name);
        HANDLE one = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
        if (one) {
            FILETIME made, ended, kernel, user;
            PROCESS_MEMORY_COUNTERS m = {.cb = sizeof m};
            if (GetProcessTimes(one, &made, &ended, &kernel, &user)) { used = (long long)(number(kernel) + number(user)) * 100; start = number(made); }
            if (GetProcessMemoryInfo(one, &m, sizeof m)) memory = (long long)m.WorkingSetSize;
            if (QueryFullProcessImageNameW(one, 0, wide, &length)) to_utf8(wide, path, sizeof path);
            CloseHandle(one);
        }
        add(&t, "%lu\t%llu\t%lld\t%lld\t%s\t%s\n", entry.th32ProcessID, (unsigned long long)start, used, memory, path, name);
    }
    CloseHandle(all);
    return t.len;
}

// A process knows only the number of the one that started it, and a number is used again. So a child has to be younger than its parent.
uint64_t vein_family_memory(uint32_t number_of) {
    enum { MOST = 512 };
    static const DWORD MAY = PROCESS_QUERY_LIMITED_INFORMATION;
    struct { DWORD pid; uint64_t born; } own[MOST];
    int count = 0;
    uint64_t sum = 0;
    HANDLE all = number_of ? CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0) : INVALID_HANDLE_VALUE;
    if (all == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W entry = {.dwSize = sizeof entry};
    // Each turn finds the children of those that are known, until there are no more.
    for (int before = -1; before != count && count < MOST;) {
        before = count;
        for (BOOL more = Process32FirstW(all, &entry); more && count < MOST; more = Process32NextW(all, &entry)) {
            int known = 0, parent = entry.th32ProcessID == number_of ? 0 : -1;
            for (int i = 0; i < count; i++) { known |= own[i].pid == entry.th32ProcessID; if (own[i].pid == entry.th32ParentProcessID) parent = i; }
            if (known || parent < 0) continue;
            HANDLE one = OpenProcess(MAY, FALSE, entry.th32ProcessID);
            if (!one) continue;
            FILETIME made, ended, kernel, user;
            PROCESS_MEMORY_COUNTERS_EX m = {.cb = sizeof m};
            uint64_t born = GetProcessTimes(one, &made, &ended, &kernel, &user) ? number(made) : 0;
            if (entry.th32ProcessID == number_of || (born && born >= own[parent].born)) {
                own[count].pid = entry.th32ProcessID;
                own[count++].born = born;
                // Also what Windows has put on the disk to make room.
                if (GetProcessMemoryInfo(one, (PROCESS_MEMORY_COUNTERS *)&m, sizeof m)) sum += m.PrivateUsage;
            }
            CloseHandle(one);
        }
    }
    CloseHandle(all);
    return sum;
}
