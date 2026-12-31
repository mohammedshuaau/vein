// A disk that never answers, for Linux: FUSE asks, and nobody reads the questions. Put it into the home of a test copy of Vein, with other files
// beside it, and see that Vein still finds those, still answers, and still quits.
//   clang -o /tmp/hang scripts/hang-probe.c && sudo /tmp/hang FOLDER "$(id -u)" SECONDS
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mount.h>
#include <unistd.h>
#include <string.h>
#include <linux/fuse.h>
int main(int c, char **v) {
    int fd = open("/dev/fuse", O_RDWR); char o[200]; if (fd < 0 || c < 4) { perror("fuse"); return 1; }
    snprintf(o, sizeof o, "fd=%d,rootmode=40000,user_id=%s,group_id=%s,allow_other", fd, v[2], v[2]);
    if (mount("hang", v[1], "fuse.hang", MS_NOSUID | MS_NODEV, o)) { perror("mount"); return 1; }
    // The greeting is answered, so that every later question waits for ever.
    char b[1 << 17]; if (read(fd, b, sizeof b) < 0) { perror("read"); return 1; }
    struct fuse_in_header *in = (void *)b; struct { struct fuse_out_header h; struct fuse_init_out i; } a; memset(&a, 0, sizeof a);
    a.h.len = sizeof a; a.h.unique = in->unique; a.i.major = 7; a.i.minor = 31; a.i.max_write = 4096; a.i.max_background = 12;
    if (write(fd, &a, sizeof a) < 0) { perror("write"); return 1; }
    puts("mounted"); fflush(stdout); sleep(atoi(v[3])); umount2(v[1], MNT_DETACH); return 0;
}
