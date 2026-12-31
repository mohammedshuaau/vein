// Isolated native watcher regression test for the two POSIX hosts. Run via test-watch.sh.
#include <assert.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int32_t vein_watch_file(const uint8_t *, size_t, uint32_t);
void vein_watch_file_end(void);
static int events[2];

void vein_post(uint32_t event) {
    assert(write(events[1], &event, sizeof event) == sizeof event);
}

static int watch(const char *path, uint32_t id) {
    return vein_watch_file((const uint8_t *)path, strlen(path), id);
}

static void put(const char *path) {
    FILE *file = fopen(path, "a");
    assert(file);
    assert(fputs("edit", file) >= 0);
    assert(!fclose(file));
}

static void expect(uint32_t id) {
    struct pollfd wait = {events[0], POLLIN, 0};
    int ready = poll(&wait, 1, id ? 3000 : 200);
    if (!id) { assert(!ready); return; }
    assert(ready == 1);
    uint32_t event;
    assert(read(events[0], &event, sizeof event) == sizeof event);
    assert(event == (0x80000000u | id));
    vein_watch_file_end();
}

int main(void) {
    char folder[] = "/tmp/vein-watch-XXXXXX";
    assert(mkdtemp(folder));
    char file[128], other[128], link[128];
    snprintf(file, sizeof file, "%s/watch", folder);
    snprintf(other, sizeof other, "%s/other", folder);
    snprintf(link, sizeof link, "%s/link", folder);
    assert(!pipe(events));
    assert(!watch(folder, 1) && !watch(file, 1));
    put(file);
    assert(!symlink(file, link));
    assert(!watch(link, 1));
    assert(watch(file, 2));
    put(other);
    expect(0);
    put(file);
    expect(2);
    assert(watch(file, 3));
    assert(!rename(other, file));
    expect(3);
    assert(watch(file, 4));
    assert(!unlink(file));
    expect(4);
    put(file);
    assert(watch(file, 5));
    assert(watch("", 5));
    put(file);
    expect(0);
    assert(!unlink(file) && !unlink(link) && !rmdir(folder));
    puts("File watch passed: invalid, missing, directory, link, unrelated, edit, replace, delete, stop");
}
