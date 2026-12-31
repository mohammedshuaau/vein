// Single-use HTTP receiver. Only the worker owns registration. The listener never calls Blood.
#pragma once
#include <ctype.h>
#include <string.h>

enum { hook_port = 49183, hook_limit = 4096, hook_timeout_ms = 1500, hook_digest = 32 };
static uint8_t expected[hook_digest];
static uint32_t delivery;
static HookSocket listener;

static int nibble(unsigned char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int matches_sender(const char *value) {
    const char prefix[] = "Bearer ";
    if (strlen(value) != sizeof prefix - 1 + 64 || memcmp(value, prefix, sizeof prefix - 1)) return 0;
    value += sizeof prefix - 1;
    for (int i = 0; i < 64; i++) if (nibble(value[i]) < 0) return 0;
    uint8_t digest[hook_digest];
    if (!hook_hash(value, digest)) return 0;
    volatile unsigned difference = 0;
    for (int i = 0; i < hook_digest; i++) difference |= digest[i] ^ expected[i];
    return difference == 0;
}

// Narrow HTTP/1.1 subset. Each field is unique. No proxy, browser, transfer coding or body.
static int authorized_request(char *buffer, size_t size) {
    const char start[] = "POST /review HTTP/1.1\r\n";
    if (size < sizeof start + 1 || memcmp(buffer, start, sizeof start - 1)) return 0;
    for (size_t i = 0; i < size; i++) {
        unsigned char c = buffer[i];
        if (c != '\r' && c != '\n' && (c < 32 || c > 126)) return 0;
    }
    char *line = buffer + sizeof start - 1;
    enum { host = 1, length = 2, auth = 4, agent = 8, accept_type = 16, connection = 32 };
    unsigned seen = 0;
    for (;;) {
        char *end = strstr(line, "\r\n");
        if (!end) return 0;
        if (line == end) return end + 2 == buffer + size && (seen & (host | length | auth)) == (host | length | auth);
        *end = 0;
        if (strpbrk(line, "\r\n")) return 0;
        char *value = strstr(line, ": ");
        if (!value) return 0;
        *value = 0;
        for (char *p = line; p < value; p++) *p = (char)tolower((unsigned char)*p);
        value += 2;
        unsigned field;
        if (!strcmp(line, "host") && !strcmp(value, "127.0.0.1:49183")) field = host;
        else if (!strcmp(line, "content-length") && !strcmp(value, "0")) field = length;
        else if (!strcmp(line, "authorization") && matches_sender(value)) field = auth;
        else if (!strcmp(line, "user-agent")) field = agent;
        else if (!strcmp(line, "accept")) field = accept_type;
        else if (!strcmp(line, "connection") && !strcmp(value, "close")) field = connection;
        else return 0;
        if (seen & field) return 0;
        seen |= field;
        line = end + 2;
    }
}

static int receive_request(HookSocket client, char *buffer) {
    uint64_t deadline = hook_time() + hook_timeout_ms;
    size_t size = 0;
    while (size < hook_limit) {
        uint64_t now = hook_time();
        if (now >= deadline || hook_wait(client, (int)(deadline - now)) != 1) return 0;
        int count = (int)recv(client, buffer + size, (int)(hook_limit - size), 0);
        if (count <= 0) return 0;
        size += (size_t)count;
        buffer[size] = 0;
        if (strstr(buffer, "\r\n\r\n")) return authorized_request(buffer, size);
    }
    return 0;
}

static void receive_webhook(void) {
    const char ok[] = "HTTP/1.1 202 Accepted\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    const char denied[] = "HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    for (;;) {
        int status = hook_wait(listener, -1);
        if (status < 0) return;
        if (!status) break;
        struct sockaddr_in peer = {0};
        HookLength size = sizeof peer;
        HookSocket client = hook_accept(listener, (struct sockaddr *)&peer, &size);
        if (client == HOOK_INVALID) {
            if (hook_retry()) continue;
            break;
        }
        char buffer[hook_limit + 1];
        if (peer.sin_addr.s_addr != htonl(INADDR_LOOPBACK) || !hook_prepare(client)) { hook_close(client); continue; }
        int accepted = receive_request(client, buffer);
        volatile char *wipe = buffer;
        for (size_t i = 0; i < sizeof buffer; i++) wipe[i] = 0;
        const char *response = accepted ? ok : denied;
        hook_reply(client, response, (int)strlen(response));
        hook_close(client);
        if (accepted) { vein_post(delivery); return; }
    }
    vein_post(delivery | 0x10000000u);
}

static int bind_webhook(const uint8_t *fingerprint, size_t length, uint32_t identifier) {
    if (length != 64 || !fingerprint) return 0;
    for (int i = 0; i < hook_digest; i++) {
        int high = nibble(fingerprint[i * 2]), low = nibble(fingerprint[i * 2 + 1]);
        if (high < 0 || low < 0) return 0;
        expected[i] = (uint8_t)(high * 16 + low);
    }
    delivery = 0x20000000u | identifier;
    struct sockaddr_in local = {0};
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    local.sin_port = htons(hook_port);
    listener = hook_socket();
    if (listener == HOOK_INVALID) return 0;
    if (hook_prepare(listener) && hook_exclusive(listener) &&
        !bind(listener, (struct sockaddr *)&local, sizeof local) && !listen(listener, 4)) return 1;
    hook_close(listener);
    return 0;
}
