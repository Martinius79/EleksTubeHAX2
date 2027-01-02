// SPDX-License-Identifier: GPL-3.0-or-later
// Remote log on the chips: log hook, ring in RTC memory, syslog over UDP.

#include "logbuf.h"

#include <errno.h>
#include <netdb.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "config.h"
#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net.h"

static const char *TAG = "logbuf";

#define POLL_MS    500
#define RETRY_MS   30000 // after a failed name lookup
#define BURST      20    // lines per round, so a full ring does not flood the WiFi buffers
#define TASK_STACK 3584

RTC_NOINIT_ATTR static logbuf_ring_t s_ring;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static vprintf_like_t s_console;
static TaskHandle_t s_task;
static volatile bool s_changed;

static const char *reset_name(esp_reset_reason_t r)
{
    switch (r) {
        case ESP_RST_POWERON:
            return "power on";
        case ESP_RST_SW:
            return "restart";
        case ESP_RST_PANIC:
            return "CRASH (panic)";
        case ESP_RST_INT_WDT:
            return "CRASH (interrupt watchdog)";
        case ESP_RST_TASK_WDT:
            return "CRASH (task watchdog)";
        case ESP_RST_WDT:
            return "HANG (hardware watchdog)";
        case ESP_RST_BROWNOUT:
            return "BROWNOUT";
        default:
            return "other";
    }
}

static void put(const char *text, size_t len)
{
    portENTER_CRITICAL_SAFE(&s_lock);
    logbuf_ring_write(&s_ring, text, len);
    portEXIT_CRITICAL_SAFE(&s_lock);
}

static int log_hook(const char *fmt, va_list args)
{
    char line[LOGBUF_LINE];
    va_list copy;
    va_copy(copy, args);
    int n = vsnprintf(line, sizeof(line), fmt, copy);
    va_end(copy);
    if (n >= (int)sizeof(line)) {
        n = sizeof(line) - 1;
        line[n - 1] = '\n';
    }
    if (n > 0) {
        put(line, (size_t)n);
    }
    return s_console(fmt, args);
}

void logbuf_init(void)
{
    logbuf_ring_init(&s_ring);
    char line[LOGBUF_LINE];
    esp_reset_reason_t reason = esp_reset_reason();
    int n = snprintf(line, sizeof(line), "\n==== start of %s, reset reason %d: %s ====\n",
                     esp_app_get_description()->version, (int)reason, reset_name(reason));
    put(line, (size_t)n);
    s_console = esp_log_set_vprintf(log_hook);
}

size_t logbuf_read(uint32_t *pos, char *out, size_t size)
{
    portENTER_CRITICAL(&s_lock);
    size_t n = logbuf_ring_read(&s_ring, pos, out, size);
    portEXIT_CRITICAL(&s_lock);
    return n;
}

static int open_target(const char *host, uint16_t port)
{
    char service[8];
    snprintf(service, sizeof(service), "%u", port);
    const struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_DGRAM};
    struct addrinfo *res = NULL;
    if (getaddrinfo(host, service, &hints, &res) != 0 || !res) {
        return -1;
    }
    int sock = socket(res->ai_family, res->ai_socktype, 0);
    if (sock >= 0 && connect(sock, res->ai_addr, res->ai_addrlen) != 0) {
        close(sock);
        sock = -1;
    }
    freeaddrinfo(res);
    return sock;
}

/** Send the waiting lines. Returns false if the socket has to be opened again. */
static bool send_lines(int sock, const char *name)
{
    static char line[LOGBUF_LINE], msg[LOGBUF_LINE + 80]; // one task only, saves stack
    for (int i = 0; i < BURST; i++) {
        portENTER_CRITICAL(&s_lock);
        uint32_t pos = s_ring.sent;
        bool ok = logbuf_ring_line(&s_ring, &pos, line, sizeof(line));
        portEXIT_CRITICAL(&s_lock);
        if (!ok) {
            return true;
        }
        int n = logbuf_format_syslog(name, line, msg, sizeof(msg));
        size_t len = n < (int)sizeof(msg) ? (size_t)n : sizeof(msg) - 1;
        if (send(sock, msg, len, 0) < 0) {
            return errno == ENOMEM; // out of buffers: same line again in the next round
        }
        s_ring.sent = pos;
    }
    return true;
}

static void syslog_task(void *arg)
{
    char host[CFG_STR_MAX] = "";
    uint16_t port = 0;
    int sock = -1;
    bool reported = false;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
        if (s_changed) {
            s_changed = false;
            char text[CFG_STR_MAX] = "";
            cfg_get_str("log.syslog", text, sizeof(text));
            if (!logbuf_parse_target(text, host, sizeof(host), &port)) {
                host[0] = '\0';
                if (text[0]) {
                    ESP_LOGW(TAG, "log.syslog: expected host or host:port");
                }
            }
            if (sock >= 0) {
                close(sock);
                sock = -1;
            }
            reported = false;
        }
        net_status_t net;
        net_get_status(&net);
        if (!host[0] || net.state != NET_CONNECTED) {
            continue;
        }
        if (sock < 0) {
            sock = open_target(host, port);
            if (!reported) { // once per setting: these lines go through the log as well
                reported = true;
                if (sock >= 0) {
                    ESP_LOGI(TAG, "sending the log to %s:%u", host, port);
                } else {
                    ESP_LOGW(TAG, "syslog server %s not found, trying again", host);
                }
            }
            if (sock < 0) {
                for (int ms = 0; ms < RETRY_MS && !s_changed; ms += POLL_MS) {
                    vTaskDelay(pdMS_TO_TICKS(POLL_MS));
                }
                continue;
            }
        }
        if (!send_lines(sock, net.host)) {
            close(sock);
            sock = -1;
        }
    }
}

/** Start the task with the first server: clocks without one do not pay for its stack. */
static esp_err_t apply(void)
{
    char text[CFG_STR_MAX] = "";
    cfg_get_str("log.syslog", text, sizeof(text));
    s_changed = true;
    if (!text[0] || s_task) {
        return ESP_OK;
    }
    return xTaskCreate(syslog_task, "syslog", TASK_STACK, NULL, 2, &s_task) == pdPASS
               ? ESP_OK
               : ESP_ERR_NO_MEM;
}

static void on_setting(const char *key, void *arg)
{
    if (!key || strcmp(key, "log.syslog") == 0) {
        esp_err_t err = apply();
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "syslog: %s", esp_err_to_name(err));
        }
    }
}

esp_err_t logbuf_start(void)
{
    ESP_RETURN_ON_ERROR(cfg_subscribe(on_setting, NULL), TAG, "settings");
    return apply();
}
