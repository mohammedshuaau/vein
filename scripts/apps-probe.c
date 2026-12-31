// Runs the Linux code of the app manager on made-up folders. Arguments: the home, and a program to end that waits.
#include "../src/platform/linux/apps.c"
#include <sys/wait.h>

int main(int argc, char **argv) {
    static uint8_t room[65536];
    if (argc != 3) return 2;
    uint64_t n = vein_login_programs((const uint8_t *)argv[1], strlen(argv[1]), room, sizeof room);
    fwrite(room, 1, n, stdout);
    pid_t child = fork();
    if (child == 0) { execl("/bin/sleep", "sleep", "30", (char *)NULL); _exit(1); }
    char dir[600], link[700];
    snprintf(dir, sizeof dir, VEIN_ROOT "/proc/%d", (int)child);
    snprintf(link, sizeof link, "%s/exe", dir);
    char make[800];
    snprintf(make, sizeof make, "mkdir -p '%s'", dir);
    if (system(make) != 0 || symlink(argv[2], link) != 0) return 3;
    int other = vein_end_process((uint32_t)child, (const uint8_t *)"/bin/other", 10, 1);
    int plain_end = vein_end_process((uint32_t)child, (const uint8_t *)"/bin/sleep", 10, 0);
    int how = 0;
    waitpid(child, &how, 0);
    printf("end %d %d %d\n", other, plain_end, WIFSIGNALED(how) && WTERMSIG(how) == SIGTERM);
    printf("first %d gone %d\n", vein_end_process(1, (const uint8_t *)"/x", 2, 1), vein_end_process(999999, (const uint8_t *)"/x", 2, 1));
    return 0;
}
