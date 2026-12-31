// Asks who is there, through the desktop's own question (polkit). Named in full, so that no other program can answer for it.
#include "vein_linux.h"

int32_t vein_authenticate(const uint8_t *reason, size_t len) {
    (void)reason; (void)len;
    Ask a = { .limit_ms = 180000 };
    return vein_ask((char *[]){ "/usr/bin/pkexec", "/usr/bin/true", NULL }, &a) == 0;
}
