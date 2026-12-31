// The font with Vein's symbols. It lives in memory, so that nothing has to be installed and no file is left behind.
#include "vein_linux.h"
#include "symbols_font.h"
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

// An open file with the font, the same one each time, or -1. Windows read it as /proc/self/fd/NUMBER for as long as Vein runs.
int32_t vein_symbol_font(void) {
    static int font = -1;
    if (font >= 0) return font;
    int fd = memfd_create("vein-symbols", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) return -1;
    for (size_t at = 0; at < sizeof SYMBOLS_FONT;) {
        ssize_t n = write(fd, SYMBOLS_FONT + at, sizeof SYMBOLS_FONT - at);
        if (n <= 0) { close(fd); return -1; }
        at += (size_t)n;
    }
    (void)fcntl(fd, F_ADD_SEALS, F_SEAL_WRITE | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL);
    font = fd;
    return font;
}
