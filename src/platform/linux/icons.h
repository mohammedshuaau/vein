// Finding the picture of an app. Drawing it is the job of pictures.c.
#pragma once
#include "vein_linux.h"

// The file with the picture that an app names in its `.desktop` file. 0 when there is none.
int vein_icon_file(const char *desktop, int side, char *out, size_t room);
// A whole file with a zero behind it, or NULL when it is empty, larger than `most`, or not a file. The caller frees it.
char *vein_read_file(const char *path, size_t most, size_t *len);
