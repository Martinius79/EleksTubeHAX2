// SPDX-License-Identifier: GPL-3.0-or-later
// Serial console commands (see cli.h).

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "board.h"
#include "cli.h"
#include "config.h"
#include "esp_console.h"
#include "esp_core_dump.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "faceview.h"
#include "factory.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#if CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
#include "hal/usb_serial_jtag_ll.h"
#endif
#include "hwclock.h"
#include "mqtt_ha.h"
#include "net.h"
#include "sdkconfig.h"
#include "storage.h"
#include "timekeeping.h"
#include "update.h"
#include "watchdog.h"

static int usage(const char *text)
{
    printf("usage: %s\n", text);
    return 1;
}

static int report(esp_err_t err)
{
    if (err != ESP_OK) {
        printf("error: %s\n", esp_err_to_name(err));
        return 1;
    }
    return 0;
}

// --- board -----------------------------------------------------------------------------------

static int cmd_board(int argc, char **argv)
{
    if (argc == 1) {
        const board_profile_t *b = board_get_active();
        printf("active: %s\n", b ? b->id : "(none - display off)");
        return 0;
    }
    if (strcmp(argv[1], "list") == 0) {
        for (size_t i = 0; i < board_profile_count(); i++) {
            const board_profile_t *b = board_profile_at(i);
            printf("  %-16s %-8s %s\n", b->id, board_chip_name(b->chip), b->name);
        }
        return 0;
    }
    if (strcmp(argv[1], "set") == 0 && argc == 3) {
        esp_err_t err = board_save_id(argv[2]);
        if (err == ESP_OK) {
            printf("saved - reboot to apply\n");
        }
        return report(err);
    }
    return usage("board [list | set <id>]");
}

// --- config ----------------------------------------------------------------------------------

static void print_item(const cfg_item_t *it)
{
    char buf[CFG_STR_MAX];
    int32_t v;
    if (it->type == CFG_TYPE_STR) {
        cfg_get_str(it->key, buf, sizeof(buf));
        if (it->secret) {
            printf("  %-13s = %s", it->key, buf[0] ? "(set)" : "(not set)");
        } else {
            printf("  %-13s = \"%s\"", it->key, buf);
        }
    } else {
        cfg_get_int(it->key, &v);
        if (it->type == CFG_TYPE_BOOL) {
            printf("  %-13s = %s", it->key, v ? "on" : "off");
        } else if (it->max > 0xFFFF) {
            printf("  %-13s = 0x%06lX", it->key, (unsigned long)v);
        } else {
            printf("  %-13s = %ld", it->key, (long)v);
        }
    }
    printf("   (%s)\n", it->help);
}

static int cmd_config(int argc, char **argv)
{
    if (argc == 1 || strcmp(argv[1], "list") == 0) {
        for (size_t i = 0; i < cfg_item_count(); i++) {
            print_item(cfg_item_at(i));
        }
        return 0;
    }
    if (strcmp(argv[1], "get") == 0 && argc == 3) {
        const cfg_item_t *it = cfg_find(argv[2]);
        if (!it) {
            return report(ESP_ERR_NOT_FOUND);
        }
        print_item(it);
        return 0;
    }
    if (strcmp(argv[1], "set") == 0 && argc >= 4) {
        const cfg_item_t *it = cfg_find(argv[2]);
        if (!it) {
            return report(ESP_ERR_NOT_FOUND);
        }
        esp_err_t err;
        if (it->type == CFG_TYPE_STR) {
            err = cfg_set_str(it->key, argv[3]);
        } else if (it->type == CFG_TYPE_BOOL) {
            bool b;
            err = cli_parse_bool(argv[3], &b);
            if (err == ESP_OK) {
                err = cfg_set_bool(it->key, b);
            }
        } else {
            int32_t v;
            err = cli_parse_int(argv[3], &v);
            if (err == ESP_OK) {
                err = cfg_set_int(it->key, v);
            }
            if (err == ESP_ERR_INVALID_ARG) {
                printf("range %ld..%ld\n", (long)it->min, (long)it->max);
            }
        }
        if (err == ESP_OK) {
            print_item(it);
        }
        return report(err);
    }
    if (strcmp(argv[1], "reset") == 0) {
        return report(cfg_reset(argc >= 3 ? argv[2] : NULL));
    }
    return usage("config [list | get <key> | set <key> <value> | reset [key]]");
}

// --- tz / time -------------------------------------------------------------------------------

static int cmd_tz(int argc, char **argv)
{
    if (argc == 1) {
        char zone[CFG_STR_MAX];
        cfg_get_str("time.tz", zone, sizeof(zone));
        printf("%s  (%s)  tzdata %s\n", zone, tz_posix(zone) ? tz_posix(zone) : "unknown",
               tz_version());
        return 0;
    }
    if (strcmp(argv[1], "list") == 0) {
        const char *prefix = argc >= 3 ? argv[2] : "";
        for (size_t i = 0; i < tz_count(); i++) {
            if (strncmp(tz_name_at(i), prefix, strlen(prefix)) == 0) {
                printf("  %s\n", tz_name_at(i));
            }
        }
        return 0;
    }
    if (strcmp(argv[1], "set") == 0 && argc == 3) {
        if (!tz_posix(argv[2])) {
            printf("unknown zone - try: tz list %.*s\n", 4, argv[2]);
            return 1;
        }
        return report(cfg_set_str("time.tz", argv[2]));
    }
    return usage("tz [list [prefix] | set <name>]");
}

static void print_time(void)
{
    time_t now = time(NULL);
    struct tm lt, ut;
    localtime_r(&now, &lt);
    gmtime_r(&now, &ut);
    char a[40], b[40];
    strftime(a, sizeof(a), "%Y-%m-%d %H:%M:%S %Z", &lt);
    strftime(b, sizeof(b), "%Y-%m-%d %H:%M:%S", &ut);
    printf("local %s, UTC %s, source %s\n", a, b, tk_source_name(tk_source()));
}

/** Active NTP servers with the reachability of their last eight requests (octal, as in ntpq). */
static void print_ntp(void)
{
    for (int i = 0; i < CONFIG_LWIP_SNTP_MAX_SERVERS; i++) {
        char name[64];
        unsigned reach;
        if (tk_sntp_server(i, name, sizeof(name), &reach)) {
            printf("ntp %d: %s, reach %03o\n", i, name, reach & 0xFF);
        }
    }
}

static int cmd_time(int argc, char **argv)
{
    if (argc == 1) {
        print_time();
        print_ntp();
        return 0;
    }
    if (strcmp(argv[1], "set") == 0 && argc >= 3) {
        char text[32];
        snprintf(text, sizeof(text), "%s%s%s", argv[2], argc >= 4 ? " " : "",
                 argc >= 4 ? argv[3] : "");
        struct tm t;
        if (cli_parse_datetime(text, &t) != ESP_OK) {
            return usage("time set YYYY-MM-DD HH:MM[:SS]   (local time)");
        }
        time_t utc = mktime(&t); // local time -> UTC using the active zone
        struct timeval tv = {.tv_sec = utc};
        settimeofday(&tv, NULL);
        tk_set_source(TK_SOURCE_MANUAL, utc);
        esp_err_t err = hwclock_set(utc);
        if (err != ESP_OK && err != ESP_ERR_NOT_SUPPORTED) {
            printf("RTC: %s\n", esp_err_to_name(err));
        }
        print_time();
        return 0;
    }
    return usage("time [set YYYY-MM-DD HH:MM[:SS]]");
}

// --- face ------------------------------------------------------------------------------------

typedef struct {
    const char *name;
    bool found;
} face_search_t;

static void print_face(const char *name, void *ctx)
{
    printf("  %s\n", name);
}

static void match_face(const char *name, void *ctx)
{
    face_search_t *f = ctx;
    f->found = f->found || strcmp(name, f->name) == 0;
}

#define PUT_LINE_BYTES 256 // data bytes per line, hex encoded
#define PUT_TMP_FILE   STORAGE_BASE "/upload.tmp"

/** Read one line from the console without echo. Returns the length, -1 if it is too long. */
static int read_raw_line(char *buf, size_t size)
{
    size_t n = 0;
    for (;;) {
        char c;
        if (read(fileno(stdin), &c, 1) != 1) {
            vTaskDelay(1);
            continue;
        }
        if (c == '\n' || c == '\r') {
            if (n == 0) {
                continue;
            }
            buf[n] = '\0';
            return (int)n;
        }
        if (n + 1 >= size) {
            return -1;
        }
        buf[n++] = c;
    }
}

/**
 * Receive a face (tools/face_upload.py): the host sends lines of hex data, each is answered with
 * "PUT <bytes so far>". Any other line aborts the upload.
 */
static esp_err_t receive_face(const char *name, long size)
{
    char *line = malloc(PUT_LINE_BYTES * 2 + 2);
    uint8_t *data = malloc(PUT_LINE_BYTES);
    FILE *f = fopen(PUT_TMP_FILE, "wb");
    esp_err_t err = !line || !data ? ESP_ERR_NO_MEM : !f ? ESP_FAIL : ESP_OK;
    long got = 0;
    if (err == ESP_OK) {
        printf("PUT 0\n");
    }
    while (err == ESP_OK && got < size) {
        size_t n = 0;
        if (read_raw_line(line, PUT_LINE_BYTES * 2 + 2) < 0) {
            err = ESP_ERR_INVALID_SIZE;
        } else {
            err = cli_parse_hex(line, data, PUT_LINE_BYTES, &n);
        }
        if (err == ESP_OK && (got + (long)n > size || fwrite(data, 1, n, f) != n)) {
            err = ESP_FAIL; // too much data or storage full
        }
        got += (long)n;
        if (err == ESP_OK) {
            printf("PUT %ld\n", got);
        }
    }
    if (f && fclose(f) != 0 && err == ESP_OK) {
        err = ESP_FAIL;
    }
    free(line);
    free(data);
    if (err != ESP_OK) {
        unlink(PUT_TMP_FILE);
        return err;
    }
    return faceview_install(PUT_TMP_FILE, name);
}

static int cmd_face(int argc, char **argv)
{
    if (argc == 1) {
        char active[CFG_STR_MAX], wanted[CFG_STR_MAX] = "";
        faceview_face_name(active, sizeof(active));
        cfg_get_str("clock.face", wanted, sizeof(wanted));
        printf("active: %s (setting: %s)\n", active, wanted);
        return 0;
    }
    if (strcmp(argv[1], "list") == 0) {
        faceview_list(print_face, NULL);
        return 0;
    }
    if (strcmp(argv[1], "set") == 0 && argc == 3) {
        face_search_t f = {.name = argv[2]};
        faceview_list(match_face, &f);
        if (!f.found) {
            printf("unknown face - try: face list\n");
            return 1;
        }
        return report(cfg_set_str("clock.face", argv[2])); // the clock task loads it
    }
    if (strcmp(argv[1], "put") == 0 && argc == 4) {
        int32_t size;
        if (cli_parse_int(argv[3], &size) != ESP_OK || size <= 0) {
            return report(ESP_ERR_INVALID_ARG);
        }
        esp_err_t err = receive_face(argv[2], size);
        if (err == ESP_OK) {
            printf("stored\n");
        }
        return report(err);
    }
    if (strcmp(argv[1], "rm") == 0 && argc == 3) {
        return report(faceview_remove(argv[2]));
    }
    if (strcmp(argv[1], "bench") == 0) {
        return report(faceview_benchmark());
    }
    if (strcmp(argv[1], "test") == 0) {
        return report(faceview_test());
    }
    return usage("face [list | set <name> | bench | test | put <name> <size> | rm <name>]");
}

static int cmd_storage(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "format") == 0 && strcmp(argv[2], "yes") == 0) {
        esp_err_t err = faceview_with_files_closed(storage_format);
        if (err == ESP_OK) {
            printf("formatted - all stored faces are gone\n");
        }
        return report(err);
    }
    if (argc != 1) {
        return usage("storage [format yes]");
    }
    storage_info_t st;
    storage_get_info(&st);
    if (!st.mounted) {
        printf("storage: not mounted (unreadable or never formatted) - storage format yes\n");
        return 1;
    }
    printf("storage: %u of %u KB used, %u KB free\n", (unsigned)(st.used / 1024),
           (unsigned)(st.total / 1024), (unsigned)((st.total - st.used) / 1024));
    return 0;
}

// --- system ----------------------------------------------------------------------------------

static int cmd_heap(int argc, char **argv)
{
    printf("free %u, minimum %u, largest block %u bytes\n",
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
           (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
           (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    return 0;
}

static int cmd_factory_reset(int argc, char **argv)
{
    bool faces = argc == 3 && strcmp(argv[2], "faces") == 0;
    if (argc < 2 || strcmp(argv[1], "yes") != 0 || (argc == 3 && !faces) || argc > 3) {
        return usage("factory-reset yes [faces]");
    }
    esp_err_t err = factory_reset(faces);
    if (err != ESP_OK) {
        return report(err);
    }
    printf("settings reset%s - restarting\n", faces ? ", faces erased" : "");
    vTaskDelay(pdMS_TO_TICKS(200)); // let the text leave the UART
    esp_restart();
    return 0;
}

/** Core dump of the last crash (P5.7): summary, or erase it. */
static int cmd_coredump(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "erase") == 0) {
        return report(esp_core_dump_image_erase());
    }
    if (argc != 1) {
        return usage("coredump [erase]");
    }
    size_t addr = 0, size = 0;
    if (esp_core_dump_image_get(&addr, &size) != ESP_OK) {
        printf("no core dump stored\n");
        return 0;
    }
    printf("core dump: %u bytes at 0x%x (download: GET /api/system/coredump)\n", (unsigned)size,
           (unsigned)addr);
    char reason[96];
    if (esp_core_dump_get_panic_reason(reason, sizeof(reason)) == ESP_OK) {
        printf("reason: %s\n", reason);
    }
    esp_core_dump_summary_t *sum = malloc(sizeof(*sum));
    if (sum && esp_core_dump_get_summary(sum) == ESP_OK) {
        printf("task %s, PC 0x%08" PRIx32 ", backtrace:", sum->exc_task, sum->exc_pc);
#if CONFIG_IDF_TARGET_ARCH_XTENSA // RISC-V summaries hold a stack dump, no backtrace
        for (uint32_t i = 0; i < sum->exc_bt_info.depth && i < 16; i++) {
            printf(" 0x%08" PRIx32, sum->exc_bt_info.bt[i]);
        }
#else
        printf(" (decode the core dump with the ELF)");
#endif
        printf("\n");
    }
    free(sum);
    return 0;
}

/** MQTT / Home Assistant connection (Phase 6). */
static int cmd_mqtt(int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        return usage("mqtt (settings: mqtt.on, mqtt.url, mqtt.user, mqtt.pass via 'config set')");
    }
    mqtt_ha_status_t st;
    mqtt_ha_get_status(&st);
    printf("state %s, %u commands%s%s", st.state, (unsigned)st.commands, st.error[0] ? ", " : "",
           st.error);
    putchar(10);
    return 0;
}

/** Firmware update from GitHub Releases (P5.2): state, check, install. */
static int cmd_update(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "check") == 0) {
        esp_err_t err = update_check();
        if (err == ESP_OK) {
            printf("checking in the background, see 'update'\n");
        }
        return report(err);
    }
    if (argc == 2 && strcmp(argv[1], "install") == 0) {
        esp_err_t err = update_install();
        if (err == ESP_OK) {
            printf("installing in the background (the clock restarts when done)\n");
        }
        return report(err);
    }
    if (argc != 1) {
        return usage("update [check | install]");
    }
    update_status_t st;
    update_get_status(&st);
    printf("running %s, newest release %s%s (from %s)\n", st.running,
           st.latest[0] ? st.latest : "not checked yet", st.available ? " - update available" : "",
           st.repo);
    printf("state %s", st.state);
    if (st.total) {
        printf(", %u of %u bytes", (unsigned)st.done, (unsigned)st.total);
    }
    printf("%s%s\n", st.error[0] ? ", last error: " : "", st.error);
    return 0;
}

/** Deliberate crash or hang, to test safe mode (P5.3), core dumps (P5.7), watchdog (P5.12). */
static int cmd_crash(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "hang") == 0) {
        watchdog_test_hang();
    }
    if (argc != 2 || strcmp(argv[1], "yes") != 0) {
        return usage("crash yes|hang (deliberate panic, or a hang only the RTC watchdog ends)");
    }
    printf("crashing\n");
    vTaskDelay(pdMS_TO_TICKS(100));
    abort();
    return 0;
}

static int cmd_reboot(int argc, char **argv)
{
    cfg_flush(); // do not lose settings changed in the last seconds
    esp_restart();
    return 0;
}

// --- wifi ------------------------------------------------------------------------------------

static void print_ap(const char *ssid, int8_t rssi, bool open, void *ctx)
{
    printf("  %4d dBm  %s%s\n", rssi, ssid[0] ? ssid : "(hidden)", open ? "  (open)" : "");
}

static int cmd_wifi(int argc, char **argv)
{
    if (argc == 1 || strcmp(argv[1], "status") == 0) {
        net_status_t st;
        net_get_status(&st);
        printf("state %s, host %s\n", net_state_name(st.state), st.host);
        if (st.ssid[0]) {
            printf("network \"%s\"", st.ssid);
            if (st.state == NET_CONNECTED) {
                printf(", ip %s, %d dBm", st.ip, st.rssi);
            } else if (st.retries) {
                printf(", %lu failed attempts, last reason %u", (unsigned long)st.retries,
                       st.reason);
            }
            printf("\n");
        }
        if (st.ap) {
            printf("setup network \"%s\" open at http://%s/, %u client(s)\n", st.ap_ssid, NET_AP_IP,
                   st.ap_clients);
        }
        return 0;
    }
    if (strcmp(argv[1], "set") == 0 && (argc == 3 || argc == 4)) {
        esp_err_t err = cfg_set_str("wifi.pass", argc == 4 ? argv[3] : "");
        if (err == ESP_OK) {
            err = cfg_set_str("wifi.ssid", argv[2]); // the change of the SSID reconnects
        }
        if (err == ESP_OK) {
            err = cfg_set_bool("wifi.on", true);
        }
        return report(err);
    }
    if (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "off") == 0) {
        return report(cfg_set_bool("wifi.on", strcmp(argv[1], "on") == 0));
    }
    if (strcmp(argv[1], "scan") == 0) {
        return report(net_scan(print_ap, NULL));
    }
    return usage("wifi [status | set <ssid> [password] | on | off | scan]");
}

esp_err_t cli_start(void)
{
    const esp_console_cmd_t cmds[] = {
        {.command = "board", .help = "board [list | set <id>]", .func = cmd_board},
        {.command = "config",
         .help = "config [list | get <key> | set <key> <value> | reset [key]]",
         .func = cmd_config},
        {.command = "tz", .help = "tz [list [prefix] | set <name>]", .func = cmd_tz},
        {.command = "time", .help = "time [set YYYY-MM-DD HH:MM[:SS]] (local)", .func = cmd_time},
        {.command = "face",
         .help = "face [list | set <name> | bench | test | put <name> <size> | rm <name>]",
         .func = cmd_face},
        {.command = "storage",
         .help = "storage [format yes] (format erases all stored faces)",
         .func = cmd_storage},
        {.command = "wifi",
         .help = "wifi [status | set <ssid> [password] | on | off | scan] (quote names with "
                 "spaces)",
         .func = cmd_wifi},
        {.command = "heap", .help = "memory statistics", .func = cmd_heap},
        {.command = "reboot", .help = "save settings and restart", .func = cmd_reboot},
        {.command = "coredump",
         .help = "coredump [erase]: summary of the last crash",
         .func = cmd_coredump},
        {.command = "mqtt", .help = "MQTT / Home Assistant state", .func = cmd_mqtt},
        {.command = "update",
         .help = "update [check | install]: firmware from GitHub Releases",
         .func = cmd_update},
        {.command = "crash",
         .help = "crash yes|hang: deliberate panic or hang (testing)",
         .func = cmd_crash},
        {.command = "factory-reset",
         .help = "factory-reset yes [faces]: all settings to defaults (with 'faces' also erase "
                 "the stored faces), then restart",
         .func = cmd_factory_reset},
    };
    esp_console_repl_t *repl = NULL;
    esp_console_repl_config_t repl_cfg = ESP_CONSOLE_REPL_CONFIG_DEFAULT();
    repl_cfg.prompt = "eth2>";
    repl_cfg.task_stack_size = 6144; // file access and decoding in "face"
#if CONFIG_ESP_CONSOLE_UART_DEFAULT || CONFIG_ESP_CONSOLE_UART_CUSTOM
    esp_console_dev_uart_config_t dev = ESP_CONSOLE_DEV_UART_CONFIG_DEFAULT();
    esp_err_t err = esp_console_new_repl_uart(&dev, &repl_cfg, &repl);
#elif CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
    // The ROM loader leaves the bus reset interrupt enabled after flashing over USB, and only a
    // power cycle clears that. The driver never acknowledges it, so the next bus reset (PC standby,
    // hub) would keep the CPU in the interrupt handler until the watchdog restarts the clock, again
    // and again. The driver enables what it needs itself.
    usb_serial_jtag_ll_disable_intr_mask(UINT32_MAX);
    esp_console_dev_usb_serial_jtag_config_t dev = ESP_CONSOLE_DEV_USB_SERIAL_JTAG_CONFIG_DEFAULT();
    esp_err_t err = esp_console_new_repl_usb_serial_jtag(&dev, &repl_cfg, &repl);
#elif CONFIG_ESP_CONSOLE_USB_CDC
    esp_console_dev_usb_cdc_config_t dev = ESP_CONSOLE_DEV_CDC_CONFIG_DEFAULT();
    esp_err_t err = esp_console_new_repl_usb_cdc(&dev, &repl_cfg, &repl);
#else
    esp_err_t err = ESP_ERR_NOT_SUPPORTED;
#endif
    if (err != ESP_OK) {
        return err;
    }
    for (size_t i = 0; i < sizeof(cmds) / sizeof(cmds[0]); i++) {
        err = esp_console_cmd_register(&cmds[i]);
        if (err != ESP_OK) {
            return err;
        }
    }
    esp_console_register_help_command();
    return esp_console_start_repl(repl);
}
