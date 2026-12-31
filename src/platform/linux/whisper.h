// What turns a recording into words: whisper.cpp with a model that the user has. dictate.c does the recording.
#pragma once
#include "vein_linux.h"

enum { MODEL_ROOM = 1024, LANGUAGE_ROOM = 8 };
typedef struct { const char *program; char model[MODEL_ROOM], language[LANGUAGE_ROOM]; } Whisper;

// 1 when all is there, or -2 and -3 as in vein_dictate. Then `why` is what to tell.
int32_t whisper_find(const uint8_t *language, size_t n, Whisper *w, const char **why);
// Writes the words into `out`, closed with a zero. 0 when it failed or `over` gave up.
int whisper_read(const Whisper *w, const char *recording, char *out, size_t room, int (*over)(void));
