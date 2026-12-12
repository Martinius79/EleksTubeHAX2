// SPDX-License-Identifier: GPL-3.0-or-later
// Remote log (P5.10): the last log lines in RTC memory. They survive a crash restart, can be read
// with GET /api/log and are sent to a syslog server if log.syslog is set.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LOGBUF_SIZE 6144 // RTC memory has 8 KB, shared with the safe mode counter
#define LOGBUF_LINE 192  // longer lines are cut
#define LOGBUF_PORT 514

// --- firmware (logbuf.c) ---

/** First call of app_main: keep the lines of the previous run, record from now on. */
void logbuf_init(void);

/** After config and network: send to the syslog server of log.syslog, follow its changes. */
esp_err_t logbuf_start(void);

/**
 * Copy log text from *pos on and advance *pos. Start with *pos = 0: lines that are no longer
 * stored are skipped. Returns the number of bytes, 0 at the end.
 */
size_t logbuf_read(uint32_t *pos, char *out, size_t size);

// --- pure logic (logbuf_core.c) ---

typedef struct {
    uint32_t magic;
    uint32_t head; // bytes written since the last power-on; position = value % LOGBUF_SIZE
    uint32_t sent; // sent to syslog up to here; survives a crash, so its last lines get out
    char data[LOGBUF_SIZE];
} logbuf_ring_t;

/** Accept the content of an earlier run, or empty the ring. Returns true if it was kept. */
bool logbuf_ring_init(logbuf_ring_t *r);
void logbuf_ring_write(logbuf_ring_t *r, const char *data, size_t len);
size_t logbuf_ring_read(const logbuf_ring_t *r, uint32_t *pos, char *out, size_t size);

/**
 * Next complete line without its line break, cut to size - 1; empty lines are skipped. Advances
 * *pos behind it. Returns false if there is no complete line yet (*pos may still skip empty or
 * overwritten text).
 */
bool logbuf_ring_line(const logbuf_ring_t *r, uint32_t *pos, char *out, size_t size);

/** "host" or "host:port" -> parts. Returns false if it is empty or invalid. */
bool logbuf_parse_target(const char *text, char *host, size_t size, uint16_t *port);

/** RFC 5424 message; the severity comes from the ESP-IDF level letter at the start of the line. */
int logbuf_format_syslog(const char *host, const char *line, char *out, size_t size);

#ifdef __cplusplus
}
#endif
