// The desktop's own message bus (D-Bus), spoken directly: no library has to be there for it, and a helper program would show the words to every user
// of the computer in its command line.
#include "bus.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

enum { FIELDS_MAX = 65536, BODY_MAX = 1 << 20, LONGEST = 1 << 27, DEPTH_MAX = 16 };

const BusPlace BUS_ITSELF = { "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus" };

void put_byte(Letter *l, uint8_t b) { if (l->at < sizeof l->data) l->data[l->at] = b; l->at++; }
void put_space(Letter *l, size_t to) { while (l->at % to) put_byte(l, 0); }
void put_number(Letter *l, uint32_t n) { put_space(l, 4); for (int i = 0; i < 4; i++) put_byte(l, (uint8_t)(n >> (8 * i))); }
static void put_letters(Letter *l, const char *text, size_t n) { for (size_t i = 0; i <= n; i++) put_byte(l, (uint8_t)text[i]); }
void put_text(Letter *l, const char *text) { size_t n = strlen(text); put_number(l, (uint32_t)n); put_letters(l, text, n); }
void put_shape(Letter *l, const char *shape) { size_t n = strlen(shape); put_byte(l, (uint8_t)n); put_letters(l, shape, n); }

List put_list(Letter *l, size_t align) {
    put_number(l, 0);
    size_t length_at = l->at - 4;
    put_space(l, align);
    return (List){ length_at, l->at };
}

void end_list(Letter *l, List list) {
    for (size_t i = 0; i < 4; i++) if (list.length_at + i < sizeof l->data) l->data[list.length_at + i] = (uint8_t)((l->at - list.from) >> (8 * i));
}

void put_pair(Letter *l, const char *key, const char *text) { put_space(l, 8); put_text(l, key); put_shape(l, "s"); put_text(l, text); }

static void put_field(Letter *l, uint8_t code, const char *shape, const char *text) {
    if (!text || !text[0]) return;
    put_space(l, 8);
    put_byte(l, code);
    put_shape(l, shape);
    if (shape[0] == 'g') put_shape(l, text); else put_text(l, text);
}

static int look_to(Look *k, size_t align, size_t room) {
    size_t at = (k->at + align - 1) / align * align;
    if (k->bad || at > k->end || k->end - at < room) { k->bad = 1; return 0; }
    k->at = at;
    return 1;
}

Look look_into(const Mail *m) { return (Look){ .data = m->body, .end = m->len, .big = m->big }; }

uint32_t look_number(Look *k) {
    if (!look_to(k, 4, 4)) return 0;
    const uint8_t *d = k->data + k->at;
    k->at += 4;
    return k->big ? (uint32_t)d[0] << 24 | (uint32_t)d[1] << 16 | (uint32_t)d[2] << 8 | d[3] : (uint32_t)d[3] << 24 | (uint32_t)d[2] << 16 | (uint32_t)d[1] << 8 | d[0];
}

static const char *letters(Look *k, size_t n) {
    if (k->bad || k->end - k->at <= n || k->data[k->at + n] != 0) { k->bad = 1; return ""; }
    const char *text = (const char *)k->data + k->at;
    k->at += n + 1;
    return text;
}

const char *look_text(Look *k) { size_t n = look_number(k); return letters(k, n); }
const char *look_shape(Look *k) { if (!look_to(k, 1, 1)) return ""; size_t n = k->data[k->at++]; return letters(k, n); }

size_t look_list(Look *k, size_t align) {
    size_t n = look_number(k);
    if (!look_to(k, align, n)) return k->at;
    return k->at + n;
}

static size_t align_of(char kind) { return strchr("({xtd", kind) ? 8 : strchr("aiusoh", kind) ? 4 : strchr("nq", kind) ? 2 : 1; }

// Where one whole kind ends in a shape.
static const char *shape_end(const char *s) {
    while (*s == 'a') s++;
    int open = 0;
    do { if (!*s) return NULL; open += *s == '(' || *s == '{'; open -= *s == ')' || *s == '}'; s++; } while (open > 0);
    return open == 0 ? s : NULL;
}

const char *look_past(Look *k, const char *shape, int depth) {
    char kind = *shape;
    const char *end = kind ? shape_end(shape) : NULL;
    if (!end || depth > DEPTH_MAX || !look_to(k, align_of(kind), 0)) { k->bad = 1; return NULL; }
    switch (kind) {
    case 'y': if (look_to(k, 1, 1)) k->at += 1; break;
    case 'n': case 'q': if (look_to(k, 2, 2)) k->at += 2; break;
    case 'b': case 'i': case 'u': case 'h': look_number(k); break;
    case 'x': case 't': case 'd': if (look_to(k, 8, 8)) k->at += 8; break;
    case 's': case 'o': look_text(k); break;
    case 'g': look_shape(k); break;
    // Nothing in a list has to be looked at to pass it.
    case 'a': { size_t to = look_list(k, align_of(shape[1])); if (!k->bad) k->at = to; break; }
    case 'v': { const char *inner = look_shape(k); if (!*inner || !look_past(k, inner, depth + 1)) k->bad = 1; break; }
    case '(': case '{': for (const char *s = shape + 1; s && s < end - 1;) s = look_past(k, s, depth + 1); break;
    default: k->bad = 1;
    }
    return k->bad ? NULL : end;
}

static int send_all(int bus, const uint8_t *data, size_t n) {
    while (n > 0) {
        ssize_t w = send(bus, data, n, MSG_NOSIGNAL);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return 0;
        data += w; n -= (size_t)w;
    }
    return 1;
}

static int read_all(int bus, uint8_t *data, size_t n) {
    while (n > 0) {
        ssize_t r = recv(bus, data, n, 0);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return 0;
        data += r; n -= (size_t)r;
    }
    return 1;
}

uint32_t bus_send(Bus *b, const BusPlace *to, const char *member, int flags, const char *shape, const Letter *body) {
    Letter head = { .at = 0 };
    size_t len = body ? body->at : 0;
    if (++b->serial == 0) b->serial = 1;
    put_byte(&head, 'l'); put_byte(&head, BUS_CALL); put_byte(&head, (uint8_t)flags); put_byte(&head, 1);
    put_number(&head, (uint32_t)len); put_number(&head, b->serial);
    List fields = put_list(&head, 8);
    put_field(&head, 1, "o", to->path);
    put_field(&head, 6, "s", to->name);
    put_field(&head, 2, "s", to->face);
    put_field(&head, 3, "s", member);
    put_field(&head, 8, "g", shape);
    end_list(&head, fields);
    put_space(&head, 8);
    if (head.at > sizeof head.data || len > sizeof body->data) return 0;
    return send_all(b->fd, head.data, head.at) && (len == 0 || send_all(b->fd, body->data, len)) ? b->serial : 0;
}

void bus_forget(Mail *m) {
    if (m->body) { explicit_bzero(m->body, m->len); free(m->body); }
    m->body = NULL;
    m->len = 0;
}

static void read_field(Look *k, Mail *m) {
    if (!look_to(k, 8, 1)) return;
    uint8_t code = k->data[k->at++];
    const char *shape = look_shape(k);
    char *to = code == 1 ? m->path : code == 2 ? m->face : code == 3 ? m->member : code == 7 ? m->sender : code == 8 ? m->shape : NULL;
    if (code == 5 && !strcmp(shape, "u")) { m->answers = look_number(k); return; }
    if (!to || (strcmp(shape, "s") && strcmp(shape, "o") && strcmp(shape, "g"))) { look_past(k, shape, 0); return; }
    const char *text = shape[0] == 'g' ? look_shape(k) : look_text(k);
    // A name that long is none that is waited for, and must not be taken for its beginning.
    if (strlen(text) < sizeof m->path) strcpy(to, text);
}

static int read_past(int fd, size_t left) {
    uint8_t junk[4096];
    for (size_t part; left; left -= part) { part = left < sizeof junk ? left : sizeof junk; if (!read_all(fd, junk, part)) return 0; }
    return 1;
}

// A message that is too long comes back empty, of no kind.
int bus_read(Bus *b, Mail *m) {
    uint8_t first[16];
    *m = (Mail){ 0 };
    if (!read_all(b->fd, first, sizeof first) || (first[0] != 'l' && first[0] != 'B')) return 0;
    Look top = { .data = first, .at = 4, .end = 16, .big = first[0] == 'B' };
    size_t len = look_number(&top);
    look_number(&top);
    size_t names = look_number(&top), padded = (names + 7) & ~(size_t)7;
    // Longer than anything that is waited for. It is read past, so that no other program can end the connection with it.
    if (names > FIELDS_MAX || len > BODY_MAX) return names <= LONGEST && len <= LONGEST && read_past(b->fd, padded + len);
    m->kind = first[1];
    m->big = top.big;
    // The fields begin at 16 in the message, which is aligned to 8 like the beginning of this.
    uint8_t *fields = malloc(padded + 1);
    m->body = malloc(len + 1);
    m->len = len;
    int whole = fields && m->body && read_all(b->fd, fields, padded) && read_all(b->fd, m->body, len);
    Look k = { .data = fields, .end = names, .big = m->big };
    while (whole && !k.bad && k.at < k.end) read_field(&k, m);
    free(fields);
    if (!whole || k.bad) { bus_forget(m); return 0; }
    return 1;
}

int bus_ask(Bus *b, const BusPlace *to, const char *member, const char *shape, const Letter *body, Mail *m) {
    uint32_t serial = bus_send(b, to, member, BUS_NO_START, shape, body);
    for (int i = 0; serial && i < 32 && bus_read(b, m); i++) {
        if (m->answers == serial && m->kind == BUS_ANSWER) return 1;
        bus_forget(m);
        if (m->answers == serial && m->kind == BUS_TROUBLE) return 0;
    }
    return 0;
}

// Takes one address such as `unix:path=/run/user/1000/bus,guid=…`. Signs are written as `%2f` in it.
static int read_address(const char *from, const char *end, struct sockaddr_un *to, socklen_t *size) {
    if (end - from < 5 || strncmp(from, "unix:", 5) != 0) return 0;
    for (const char *key = from + 5; key < end;) {
        const char *stop = memchr(key, ',', (size_t)(end - key));
        if (!stop) stop = end;
        int hidden = strncmp(key, "abstract=", 9) == 0, plain = strncmp(key, "path=", 5) == 0;
        if (hidden || plain) {
            size_t at = hidden ? 1 : 0;
            for (const char *c = key + (hidden ? 9 : 5); c < stop; c++) {
                if (at + 1 >= sizeof to->sun_path) return 0;
                unsigned sign = (unsigned char)*c;
                if (*c == '%') { if (stop - c < 3 || sscanf(c + 1, "%2x", &sign) != 1) return 0; c += 2; }
                to->sun_path[at++] = (char)sign;
            }
            *size = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + at + (plain ? 1 : 0));
            return at > (hidden ? 1u : 0u);
        }
        key = stop + 1;
    }
    return 0;
}

// Tells the bus who is there, and learns the name that it gives.
static int greet(Bus *b) {
    char who[24], hello[96] = { 0 }, line[128];
    int n = snprintf(who, sizeof who, "%u", (unsigned)geteuid()), at = 1 + snprintf(hello + 1, sizeof hello - 1, "AUTH EXTERNAL ");
    for (int i = 0; i < n; i++) at += snprintf(hello + at, sizeof hello - (size_t)at, "%02x", (unsigned char)who[i]);
    at += snprintf(hello + at, sizeof hello - (size_t)at, "\r\n");
    size_t got = 0;
    if (!send_all(b->fd, (uint8_t *)hello, (size_t)at)) return 0;
    while (got + 1 < sizeof line && read_all(b->fd, (uint8_t *)line + got, 1)) if (line[got++] == '\n') break;
    Mail m;
    if (got < 4 || strncmp(line, "OK ", 3) != 0 || !send_all(b->fd, (const uint8_t *)"BEGIN\r\n", 7) || !bus_ask(b, &BUS_ITSELF, "Hello", NULL, NULL, &m)) return 0;
    Look k = look_into(&m);
    snprintf(b->own, sizeof b->own, "%s", look_text(&k));
    bus_forget(&m);
    return b->own[0] == ':';
}

int bus_open(Bus *b, int patience) {
    char usual[128] = "";
    const char *all = getenv("DBUS_SESSION_BUS_ADDRESS"), *run = getenv("XDG_RUNTIME_DIR");
    *b = (Bus){ .fd = -1 };
    if (!all || !all[0]) {
        if (!run || !run[0] || snprintf(usual, sizeof usual, "unix:path=%s/bus", run) >= (int)sizeof usual) return 0;
        all = usual;
    }
    for (const char *one = all; *one;) {
        const char *end = strchrnul(one, ';');
        struct sockaddr_un to = { .sun_family = AF_UNIX };
        socklen_t size = 0;
        b->fd = read_address(one, end, &to, &size) ? socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0) : -1;
        one = *end ? end + 1 : end;
        if (b->fd < 0) continue;
        struct timeval wait = { .tv_sec = patience };
        setsockopt(b->fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
        setsockopt(b->fd, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof wait);
        if (connect(b->fd, (struct sockaddr *)&to, size) == 0 && greet(b)) return 1;
        bus_close(b);
    }
    return 0;
}

void bus_close(Bus *b) {
    if (b->fd >= 0) close(b->fd);
    b->fd = -1;
}
