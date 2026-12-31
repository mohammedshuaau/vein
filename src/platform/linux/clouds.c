// Which folders belong to a cloud or a network. The file index asks. Clouds reach Linux as a mounted disk (rclone, onedriver, GNOME's own),
// or as ordinary files that a program keeps up to date, and those are like any others.
#include "vein_linux.h"
#include <limits.h>
#include <mntent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// Disks of this computer that also go through FUSE.
static int is_local_fuse(const char *type) {
    static const char *const local[] = { "fuseblk", "fuse.ntfs", "fuse.ntfs-3g", "fuse.exfat", "fuse.ext2", "fuse.gocryptfs", "fuse.cryfs", "fuse.encfs", "fuse.mergerfs", "fuse.bindfs", "fuse.lxcfs", "fuse.portal" };
    for (size_t i = 0; i < sizeof local / sizeof *local; i++) if (strcmp(type, local[i]) == 0) return 1;
    return 0;
}

static int is_away(const char *type) {
    static const char *const far[] = { "nfs", "nfs4", "cifs", "smb3", "smbfs", "9p", "afs", "ceph", "davfs", "sshfs", "autofs" };
    for (size_t i = 0; i < sizeof far / sizeof *far; i++) if (strcmp(type, far[i]) == 0) return 1;
    return strncmp(type, "fuse", 4) == 0 && strcmp(type, "fusectl") != 0 && !is_local_fuse(type);
}

// Only the list of the system is read. The disks themselves are not asked, because one that does not answer would hold this up.
uint64_t vein_cloud_folders(const uint8_t *home, size_t n, uint8_t *out, size_t room) {
    (void)home;
    (void)n;
    FILE *list = setmntent("/proc/self/mounts", "re");
    if (!list) return 0;
    size_t used = 0;
    struct mntent one;
    char words[4 * PATH_MAX], line[PATH_MAX + 8];
    while (getmntent_r(list, &one, words, sizeof words)) {
        if (!is_away(one.mnt_type) || strchr(one.mnt_dir, '\n')) continue;
        int letters = snprintf(line, sizeof line, "away\t%s\n", one.mnt_dir);
        if (letters <= 0 || (size_t)letters >= sizeof line) continue;
        if (used + (size_t)letters <= room) memcpy(out + used, line, (size_t)letters);
        used += (size_t)letters;
    }
    endmntent(list);
    return used;
}

// Linux has no mark for a folder that is only in a cloud.
uint32_t vein_folder_here(const uint8_t *s, size_t n) {
    char path[PATH_MAX];
    struct stat st;
    if (n == 0 || n >= sizeof path) return 0;
    memcpy(path, s, n);
    path[n] = 0;
    return lstat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

void vein_leave(uint32_t code) { _exit((int)code); }
