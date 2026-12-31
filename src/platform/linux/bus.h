// The desktop's own message bus (D-Bus), spoken directly, for speech.c and shortcut.c. One connection belongs to one thread, so nothing here needs a lock.
#pragma once
#include "vein_linux.h"

enum { BUS_CALL = 1, BUS_ANSWER = 2, BUS_TROUBLE = 3, BUS_SIGNAL = 4 };
// Asks the bus not to answer, or not to start a program that is not there.
enum { BUS_NO_ANSWER = 1, BUS_NO_START = 2 };

typedef struct { int fd; uint32_t serial; char own[64]; } Bus;

// Something that is being written. What does not fit is counted and not written, and then never sent.
typedef struct { uint8_t data[8192]; size_t at; } Letter;

// Something that is being read. `bad` once it says something that cannot be.
typedef struct { const uint8_t *data; size_t at, end; int big, bad; } Look;

// One message. `body` belongs to it until bus_forget.
typedef struct { uint8_t kind; uint32_t answers; char path[256], face[256], member[256], sender[256], shape[256]; uint8_t *body; size_t len; int big; } Mail;

typedef struct { const char *name, *path, *face; } BusPlace;
extern const BusPlace BUS_ITSELF;

void put_byte(Letter *l, uint8_t b);
void put_space(Letter *l, size_t to);
void put_number(Letter *l, uint32_t n);
void put_text(Letter *l, const char *text);
void put_shape(Letter *l, const char *shape);
// A list is begun with how its parts are aligned, and ended with what that gave.
typedef struct { size_t length_at, from; } List;
List put_list(Letter *l, size_t align);
void end_list(Letter *l, List list);
// One pair of a{sv} with a text as its value.
void put_pair(Letter *l, const char *key, const char *text);

Look look_into(const Mail *m);
uint32_t look_number(Look *k);
// Points into the message, and always ends with a zero there. Empty text when it is damaged.
const char *look_text(Look *k);
const char *look_shape(Look *k);
// Where the list ends that begins here.
size_t look_list(Look *k, size_t align);
// Passes over the next value of `shape`, and answers what comes behind it in the shape. NULL when it makes no sense.
const char *look_past(Look *k, const char *shape, int depth);

// 1 when the bus answered. It never waits longer than `patience` seconds for one piece.
int bus_open(Bus *b, int patience);
void bus_close(Bus *b);
// The number of the message, or 0 when it could not be sent.
uint32_t bus_send(Bus *b, const BusPlace *to, const char *member, int flags, const char *shape, const Letter *body);
// Reads one whole message. 0 when the connection is of no use any more.
int bus_read(Bus *b, Mail *m);
// Sends, and waits for the answer. What else arrives meanwhile is lost. 1 answered, 0 not or with trouble.
int bus_ask(Bus *b, const BusPlace *to, const char *member, const char *shape, const Letter *body, Mail *m);
void bus_forget(Mail *m);
