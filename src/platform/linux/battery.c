// Power-supply uevents trigger a fresh read. Ignore peripheral batteries and userspace messages.
#include "listener.h"
#include <dirent.h>
#include <fcntl.h>
#include <linux/netlink.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

static VeinListener battery;

static int attribute(int folder, const char *name, char *out, size_t capacity) {
    int fd = openat(folder, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return 0;
    ssize_t count = read(fd, out, capacity - 1);
    close(fd);
    if (count < 1) return 0;
    out[count] = 0;
    out[strcspn(out, "\n")] = 0;
    return 1;
}

static int capacity_of(int folder) {
    char value[32];
    if (!attribute(folder, "type", value, sizeof value) || strcmp(value, "Battery")) return -1;
    if (attribute(folder, "scope", value, sizeof value) && !strcmp(value, "Device")) return -1;
    if (attribute(folder, "present", value, sizeof value) && !strcmp(value, "0")) return -1;
    if (!attribute(folder, "capacity", value, sizeof value)) return -1;
    int level;
    char extra;
    if (sscanf(value, "%3d%c", &level, &extra) != 1 || level < 0 || level > 100) return -1;
    return level;
}

int32_t vein_battery_level(void) {
    DIR *supplies = opendir("/sys/class/power_supply");
    if (!supplies) return -1;
    int level = -1;
    struct dirent *entry;
    while ((entry = readdir(supplies))) {
        if (entry->d_name[0] == '.') continue;
        int folder = openat(dirfd(supplies), entry->d_name, O_DIRECTORY | O_RDONLY | O_CLOEXEC);
        if (folder < 0) continue;
        int sample = capacity_of(folder);
        close(folder);
        if (sample >= 0 && (level < 0 || sample < level)) level = sample;
    }
    closedir(supplies);
    return level;
}

static int power_changed(int fd) {
    char bytes[8192];
    struct sockaddr_nl sender = {0};
    socklen_t size = sizeof sender;
    ssize_t count = recvfrom(fd, bytes, sizeof bytes, MSG_DONTWAIT, (struct sockaddr *)&sender, &size);
    if (count < 1 || sender.nl_pid != 0) return 0;
    const char field[] = "SUBSYSTEM=power_supply";
    for (size_t i = 0; i + sizeof field <= (size_t)count; i++) {
        if ((!i || !bytes[i - 1]) && !memcmp(bytes + i, field, sizeof field)) return 1;
    }
    return 0;
}

int32_t vein_watch_battery(uint32_t identifier) {
    end_listener(&battery);
    if (!identifier) return 1;
    int fd = socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC, NETLINK_KOBJECT_UEVENT);
    if (fd < 0) return 0;
    struct sockaddr_nl local = {.nl_family = AF_NETLINK, .nl_groups = 1};
    if (bind(fd, (struct sockaddr *)&local, sizeof local)) { close(fd); return 0; }
    return start_listener(&battery, fd, 0x20000000u | identifier, power_changed);
}
