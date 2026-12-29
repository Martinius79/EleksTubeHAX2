// SPDX-License-Identifier: GPL-3.0-or-later
// The settings table. Adding an item needs no migration (missing keys read as default);
// renaming or re-scaling one needs a migration step and a CFG_SCHEMA_VERSION bump.

#include "config_internal.h"

// clang-format off
const cfg_item_t cfg_items[] = {
    // key              type           def        min  max        def_str          len help, secret
    {"dev.name",     CFG_TYPE_STR,  0,         0,   0,         "",              31, "Device name (empty: board name)", 0},
    {"wifi.on",      CFG_TYPE_BOOL, 1,         0,   1,         NULL,            0,  "WiFi enabled", 0},
    {"wifi.ssid",    CFG_TYPE_STR,  0,         0,   0,         "",              32, "WiFi network name", 0},
    {"wifi.pass",    CFG_TYPE_STR,  0,         0,   0,         "",              63, "WiFi password", 1},
    {"wifi.ap",      CFG_TYPE_INT,  1,         0,   2,         NULL,            0,  "Setup network: 0 never, 1 when needed, 2 always", 0},
    {"wifi.appass",  CFG_TYPE_STR,  0,         0,   0,         "",              63, "Password of the setup network (8+ characters, empty: open)", 1},
    {"api.pass",     CFG_TYPE_STR,  0,         0,   0,         "",              63, "Password for the web UI and REST API (empty: none)", 1},
    {"time.tz",      CFG_TYPE_STR,  0,         0,   0,         "Europe/Berlin", 47, "Time zone, IANA name", 0},
    {"time.ntp_on",  CFG_TYPE_BOOL, 1,         0,   1,         NULL,            0,  "Sync time via NTP", 0},
    {"time.ntp",     CFG_TYPE_STR,  0,         0,   0,         "pool.ntp.org",  63, "NTP server", 0},
    {"time.ntp2",    CFG_TYPE_STR,  0,         0,   0,         "time.cloudflare.com", 63, "Second NTP server (empty: none)", 0},
    {"time.ntp3",    CFG_TYPE_STR,  0,         0,   0,         "",              63, "Third NTP server (empty: none)", 0},
    {"time.ntp_min", CFG_TYPE_INT,  60,        1,   1440,      NULL,            0,  "NTP sync interval in minutes", 0},
    {"time.ntp_dhcp", CFG_TYPE_BOOL, 0,        0,   1,         NULL,            0,  "Also use the NTP server from DHCP (router)", 0},
    {"clock.24h",    CFG_TYPE_BOOL, 1,         0,   1,         NULL,            0,  "24-hour format", 0},
    {"clock.lead0",  CFG_TYPE_BOOL, 1,         0,   1,         NULL,            0,  "Show leading zero of the hour", 0},
    {"clock.digits", CFG_TYPE_INT,  0,         0,   2,         NULL,            0,  "Time on the tubes: 0 with seconds, 1 HH:MM on the left, 2 HH:MM on the right", 0},
    {"clock.blink",  CFG_TYPE_BOOL, 1,         0,   1,         NULL,            0,  "HH:MM: the colon blinks", 0},
    {"clock.ampm",   CFG_TYPE_BOOL, 1,         0,   1,         NULL,            0,  "HH:MM in 12-hour format: AM / PM on the spare tube", 0},
    {"clock.face",   CFG_TYPE_STR,  0,         0,   0,         "nixie-glow",    31, "Active clock face", 0},
    {"date.mode",    CFG_TYPE_INT,  0,         0,   2,         NULL,            0,  "Show the date: 0 off, 1 alternating with the time, 2 only the date", 0},
    {"date.format",  CFG_TYPE_INT,  0,         0,   2,         NULL,            0,  "Order of the date: 0 day month year, 1 month day year, 2 year month day", 0},
    {"date.year",    CFG_TYPE_BOOL, 1,         0,   1,         NULL,            0,  "Date with the year; off: day and month with a dot", 0},
    {"date.every",   CFG_TYPE_INT,  60,        10,  3600,      NULL,            0,  "Alternating: the date comes once in this many seconds", 0},
    {"date.secs",    CFG_TYPE_INT,  5,         1,   60,        NULL,            0,  "Alternating: show the date for this many seconds (at most half of date.every)", 0},
    {"disp.bright",  CFG_TYPE_INT,  255,       0,   255,       NULL,            0,  "Display brightness", 0},
    {"disp.on",      CFG_TYPE_BOOL, 1,         0,   1,         NULL,            0,  "Displays on (the power button switches them; on again after a power loss)", 0},
    {"disp.hwdim",   CFG_TYPE_BOOL, 1,         0,   1,         NULL,            0,  "IPSTube Gen1 only: dim by PWM (off: scale the pixels, for old boards without the Q1 transistor)", 0},
    {"night.on",     CFG_TYPE_BOOL, 1,         0,   1,         NULL,            0,  "Night mode enabled", 0},
    {"night.start",  CFG_TYPE_INT,  22 * 60,   0,   24 * 60 - 1, NULL,          0,  "Night start, minutes after midnight", 0},
    {"night.end",    CFG_TYPE_INT,  7 * 60,    0,   24 * 60 - 1, NULL,          0,  "Night end, minutes after midnight", 0},
    {"night.bright", CFG_TYPE_INT,  51,        0,   255,       NULL,            0,  "Display brightness at night", 0},
    {"night.led",    CFG_TYPE_INT,  26,        0,   255,       NULL,            0,  "Backlight brightness at night", 0},
    {"night.mode",   CFG_TYPE_INT,  -1,        -1,  13,        NULL,            0,  "Backlight effect at night: -1 as by day, else as in led.mode (0 off)", 0},
    {"led.mode",     CFG_TYPE_INT,  1,         0,   13,        NULL,            0,  "Backlight: 0 off, 1 constant, 2 rainbow, 3 pulse, 4 breath, 5 gradient, 6 nixie glow, 7 colour wave, 8 seconds, 9 digit flash, 10 candle, 11 sparkle, 12 scanner, 13 duo scanner", 0},
    {"led.bright",   CFG_TYPE_INT,  128,       0,   255,       NULL,            0,  "Backlight brightness", 0},
    {"led.color",    CFG_TYPE_INT,  0xFF890E,  0,   0xFFFFFF,  NULL,            0,  "Backlight colour 0xRRGGBB", 0},
    {"led.color2",   CFG_TYPE_INT,  0xFF6E54,  0,   0xFFFFFF,  NULL,            0,  "Second colour 0xRRGGBB: gradient, colour wave, duo scanner", 0},
    {"led.speed",    CFG_TYPE_INT,  100,       10,  400,       NULL,            0,  "Speed of the moving effects, percent", 0},
    {"led.rev",      CFG_TYPE_BOOL, 0,         0,   1,         NULL,            0,  "Effects run from right to left", 0},
    {"led.chime",    CFG_TYPE_BOOL, 0,         0,   1,         NULL,            0,  "A rainbow runs across the LEDs at every full hour", 0},
    {"led.count",    CFG_TYPE_INT,  0,         0,   64,        NULL,            0,  "Number of backlight LEDs, e.g. 34 with the IPSTube LED stripe (0: board default; applies after a restart)", 0},
    {"led.last",     CFG_TYPE_INT,  0,         0,   13,        NULL,            0,  "Effect the power button switched off and brings back (0: none)", 0},
    {"led2.mode",    CFG_TYPE_INT,  -1,        -1,  13,        NULL,            0,  "LED stripe (more than 6 LEDs): -1 as the tubes, else its own effect as in led.mode", 0},
    {"led2.bright",  CFG_TYPE_INT,  255,       0,   255,       NULL,            0,  "LED stripe: brightness relative to the LEDs of the tubes (255: the same)", 0},
    {"led2.color",   CFG_TYPE_INT,  0xFF890E,  0,   0xFFFFFF,  NULL,            0,  "LED stripe: colour 0xRRGGBB of its own effect", 0},
    {"led2.color2",  CFG_TYPE_INT,  0xFF6E54,  0,   0xFFFFFF,  NULL,            0,  "LED stripe: second colour 0xRRGGBB of its own effect", 0},
    {"led2.speed",   CFG_TYPE_INT,  100,       10,  400,       NULL,            0,  "LED stripe: speed of its own effect, percent", 0},
    {"led2.rev",     CFG_TYPE_BOOL, 0,         0,   1,         NULL,            0,  "LED stripe: effects run against the direction of the tubes", 0},
    {"led2.last",    CFG_TYPE_INT,  0,         0,   13,        NULL,            0,  "LED stripe: effect the power button switched off and brings back (0: none)", 0},
    {"menu.style",   CFG_TYPE_INT,  1,         0,   1,         NULL,            0,  "On-device menu: 0 text strip, 1 tiles", 0},
    {"menu.color",   CFG_TYPE_INT,  0xFFA030,  0,   0xFFFFFF,  NULL,            0,  "Menu text colour 0xRRGGBB (also the face name)", 0},
    {"menu.dim",     CFG_TYPE_INT,  0xD08830,  0,   0xFFFFFF,  NULL,            0,  "Menu secondary text: hints, other entries", 0},
    {"menu.edit",    CFG_TYPE_INT,  0xFFFFFF,  0,   0xFFFFFF,  NULL,            0,  "Menu colour of the value being changed", 0},
    {"menu.blink",   CFG_TYPE_INT,  500,       0,   2000,      NULL,            0,  "Blink period of the field being changed, ms (0: no blinking)", 0},
    {"menu.timeout", CFG_TYPE_INT,  30,        5,   600,       NULL,            0,  "Leave the menu after this many seconds without input", 0},
    {"clock.namems", CFG_TYPE_INT,  2500,      0,   10000,     NULL,            0,  "Show the face name this long after a face change, ms (0: off)", 0},
    {"mqtt.on",      CFG_TYPE_BOOL, 0,         0,   1,         NULL,            0,  "MQTT / Home Assistant enabled", 0},
    {"mqtt.url",     CFG_TYPE_STR,  0,         0,   0,         "",              63, "MQTT broker, e.g. mqtt://homeassistant.local (mqtts:// for TLS)", 0},
    {"mqtt.user",    CFG_TYPE_STR,  0,         0,   0,         "",              63, "MQTT user name", 0},
    {"mqtt.pass",    CFG_TYPE_STR,  0,         0,   0,         "",              63, "MQTT password", 1},
    {"mqtt.base",    CFG_TYPE_STR,  0,         0,   0,         "elekstubehax2", 31, "Base of the clock's MQTT topics (<base>/<host name>/...)", 0},
    {"mqtt.disc",    CFG_TYPE_STR,  0,         0,   0,         "homeassistant", 31, "Home Assistant discovery prefix (empty: no discovery)", 0},
    {"upd.mode",     CFG_TYPE_INT,  0,         0,   2,         NULL,            0,  "Firmware updates from GitHub: 0 only on request, 1 check daily, 2 also install at night", 0},
    {"upd.repo",     CFG_TYPE_STR,  0,         0,   0,         "Martinius79/EleksTubeHAX2", 63, "Release source: GitHub repository owner/name, or URL of a directory with manifest.json", 0},
    {"log.syslog",   CFG_TYPE_STR,  0,         0,   0,         "",              63, "Send the log to a syslog server (UDP), host or host:port (empty: off)", 0},
};
// clang-format on

const size_t cfg_item_total = sizeof(cfg_items) / sizeof(cfg_items[0]);

// Built-in migrations: cfg_builtin_migrations[n] upgrades schema n to n + 1.
// Version 1 is the first schema, so data without a schema key needs no conversion.
static esp_err_t migrate_0_to_1(const cfg_backend_t *backend)
{
    (void)backend;
    return ESP_OK;
}

const cfg_migration_t cfg_builtin_migrations[CFG_SCHEMA_VERSION] = {migrate_0_to_1};
