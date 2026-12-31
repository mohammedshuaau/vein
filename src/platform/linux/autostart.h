// What a desktop file says that starts a program at login. Used for the list of them and for Vein's own.
#pragma once
#include "vein_linux.h"
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct { char name[512], program[1024]; int off; } Autostart;

static int is_true(const char *text) { return strcmp(text, "true") == 0 || strcmp(text, "True") == 0 || strcmp(text, "1") == 0; }

// 0 when there is no such file that can be read.
static int read_autostart(const char *file, Autostart *a) {
    char line[2048];
    int inside = 0;
    *a = (Autostart){ 0 };
    // Opening a pipe would wait for ever, so only an ordinary file is read.
    int fd = open(file, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    struct stat now;
    if (fd < 0) return 0;
    if (fstat(fd, &now) != 0 || !S_ISREG(now.st_mode) || now.st_size > 1024 * 1024) { close(fd); return 0; }
    FILE *in = fdopen(fd, "r");
    if (!in) { close(fd); return 0; }
    while (fgets(line, sizeof line, in)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] == '[') { inside = strcmp(line, "[Desktop Entry]") == 0; continue; }
        char *value = strchr(line, '=');
        if (!inside || !value) continue;
        *value++ = 0;
        if (strcmp(line, "Name") == 0) snprintf(a->name, sizeof a->name, "%s", value);
        else if (strcmp(line, "Exec") == 0) snprintf(a->program, sizeof a->program, "%s", value);
        // A desktop switches an entry off by a line in its file, not by taking the file away.
        else if (strcmp(line, "Hidden") == 0) a->off |= is_true(value);
        else if (strcmp(line, "X-GNOME-Autostart-enabled") == 0) a->off |= !is_true(value);
    }
    fclose(in);
    return 1;
}
