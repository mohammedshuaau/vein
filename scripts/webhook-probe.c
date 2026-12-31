// A test worker. Only the public fingerprint enters this process through stdin.
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>

int32_t vein_watch_webhook(const uint8_t *, size_t, uint32_t);
static uint32_t received;
void vein_post(uint32_t value) { received = value; }

int main(void) {
    char line[128];
    uint32_t id = 0;
    while (fgets(line, sizeof line, stdin)) {
        size_t count = 0;
        while (line[count] && line[count] != '\n') count++;
        if (!count) {
            if (!vein_watch_webhook(NULL, 0, 0)) return 1;
            printf("%u\n", received);
            received = 0;
        } else {
            puts(vein_watch_webhook((const uint8_t *)line, count, ++id) ? "armed" : "failed");
        }
        fflush(stdout);
    }
    return vein_watch_webhook(NULL, 0, 0) ? 0 : 1;
}
