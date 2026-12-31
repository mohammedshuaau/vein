// Which folders belong to a cloud or a network, and which of their folders are really on this Mac. The file index asks.
#import "vein_mac.h"
#include <stdlib.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>

// Every cloud that uses Apple's File Provider lives in the first one: Google Drive, OneDrive, Dropbox, Box. iCloud Drive is the second.
uint64_t vein_cloud_folders(const uint8_t *home, size_t n, uint8_t *out, size_t room) {
    @autoreleasepool {
        NSString *own = [[NSString alloc] initWithBytes:home length:n encoding:NSUTF8StringEncoding];
        NSMutableString *said = [NSMutableString string];
        for (NSString *name in @[ @"Library/CloudStorage", @"Library/Mobile Documents" ])
            if (own.length) [said appendFormat:@"away\t%@\n", [own stringByAppendingPathComponent:name]];
        // Without waiting: a disk on the network that does not answer must not hold this up.
        int count = getfsstat(NULL, 0, MNT_NOWAIT);
        struct statfs *disks = count > 0 ? calloc((size_t)count, sizeof *disks) : NULL;
        if (disks) {
            count = getfsstat(disks, count * (int)sizeof *disks, MNT_NOWAIT);
            for (int i = 0; i < count; i++) {
                if (disks[i].f_flags & MNT_LOCAL) continue;
                NSString *path = [NSFileManager.defaultManager stringWithFileSystemRepresentation:disks[i].f_mntonname length:strlen(disks[i].f_mntonname)];
                if (path.length && [path rangeOfCharacterFromSet:NSCharacterSet.newlineCharacterSet].location == NSNotFound) [said appendFormat:@"away\t%@\n", path];
            }
            free(disks);
        }
        NSData *data = [said dataUsingEncoding:NSUTF8StringEncoding];
        if (data.length <= room) memcpy(out, data.bytes, data.length);
        return data.length;
    }
}

// Listing a folder that is only in the cloud makes the system fetch it, and wait for the network.
uint32_t vein_folder_here(const uint8_t *s, size_t n) {
    char path[PATH_MAX];
    struct stat st;
    if (n == 0 || n >= sizeof path) return 0;
    memcpy(path, s, n);
    path[n] = 0;
    return lstat(path, &st) == 0 && S_ISDIR(st.st_mode) && !(st.st_flags & SF_DATALESS);
}

void vein_leave(uint32_t code) { _exit((int)code); }
