// SPDX-License-Identifier: GPL-3.0-or-later
// Remote log: ring buffer, syslog target and message format. No hardware access, host-tested.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "logbuf.h"

#define MAGIC (0x4C4F4731u ^ LOGBUF_SIZE) // changes with the layout

bool logbuf_ring_init(logbuf_ring_t *r)
{
    if (r->magic == MAGIC && r->sent <= r->head) {
        return true;
    }
    memset(r, 0, sizeof(*r));
    r->magic = MAGIC;
    return false;
}

void logbuf_ring_write(logbuf_ring_t *r, const char *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        r->data[(r->head + i) % LOGBUF_SIZE] = data[i];
    }
    r->head += (uint32_t)len;
}

/** Move a position whose text is overwritten to the start of the oldest complete line. */
static uint32_t clamp(const logbuf_ring_t *r, uint32_t pos)
{
    uint32_t oldest = r->head > LOGBUF_SIZE ? r->head - LOGBUF_SIZE : 0;
    if (pos > r->head) {
        return r->head;
    }
    if (pos >= oldest) {
        return pos;
    }
    for (pos = oldest; pos < r->head; pos++) {
        if (r->data[pos % LOGBUF_SIZE] == '\n') {
            return pos + 1;
        }
    }
    return oldest;
}

size_t logbuf_ring_read(const logbuf_ring_t *r, uint32_t *pos, char *out, size_t size)
{
    *pos = clamp(r, *pos);
    size_t n = 0;
    while (n < size && *pos < r->head) {
        out[n++] = r->data[(*pos)++ % LOGBUF_SIZE];
    }
    return n;
}

bool logbuf_ring_line(const logbuf_ring_t *r, uint32_t *pos, char *out, size_t size)
{
    *pos = clamp(r, *pos);
    size_t n = 0;
    for (uint32_t p = *pos; p < r->head; p++) {
        char c = r->data[p % LOGBUF_SIZE];
        if (c == '\n') {
            if (n > 0) {
                out[n] = '\0';
                *pos = p + 1;
                return true;
            }
            *pos = p + 1;
        } else if (c != '\r' && n + 1 < size) {
            out[n++] = c;
        }
    }
    return false;
}

bool logbuf_parse_target(const char *text, char *host, size_t size, uint16_t *port)
{
    size_t len = strcspn(text, ":");
    if (len == 0 || len >= size || strcspn(text, " /") < len) {
        return false;
    }
    long number = LOGBUF_PORT;
    if (text[len] == ':') {
        char *end;
        number = strtol(text + len + 1, &end, 10);
        if (end == text + len + 1 || *end || number < 1 || number > 65535) {
            return false;
        }
    }
    memcpy(host, text, len);
    host[len] = '\0';
    *port = (uint16_t)number;
    return true;
}

int logbuf_format_syslog(const char *host, const char *line, char *out, size_t size)
{
    int severity = 6; // informational
    if (line[0] && line[1] == ' ') {
        severity = line[0] == 'E' ? 3 : line[0] == 'W' ? 4 : line[0] == 'D' ? 7 : 6;
    }
    // facility 1 (user). No time: the clock may not know it yet, the server adds its own.
    return snprintf(out, size, "<%d>1 - %s elekstubehax2 - - - %s", 8 + severity, host, line);
}
