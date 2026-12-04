// SPDX-License-Identifier: GPL-3.0-or-later
// The settings table. Adding an item needs no migration (missing keys read as default);
// renaming or re-scaling one needs a migration step and a CFG_SCHEMA_VERSION bump.

#include "config_internal.h"

// clang-format off
const cfg_item_t cfg_items[] = {
    // key              type           def        min  max        def_str          len help
    {"dev.name",     CFG_TYPE_STR,  0,         0,   0,         "",              31, "Device name (empty: board name)"},
    {"time.tz",      CFG_TYPE_STR,  0,         0,   0,         "Europe/Berlin", 47, "Time zone, IANA name"},
    {"time.ntp_on",  CFG_TYPE_BOOL, 1,         0,   1,         NULL,            0,  "Sync time via NTP"},
    {"time.ntp",     CFG_TYPE_STR,  0,         0,   0,         "pool.ntp.org",  63, "NTP server"},
    {"clock.24h",    CFG_TYPE_BOOL, 1,         0,   1,         NULL,            0,  "24-hour format"},
    {"clock.lead0",  CFG_TYPE_BOOL, 0,         0,   1,         NULL,            0,  "Show leading zero of the hour"},
    {"clock.face",   CFG_TYPE_STR,  0,         0,   0,         "minimal",       31, "Active clock face"},
    {"disp.bright",  CFG_TYPE_INT,  255,       0,   255,       NULL,            0,  "Display brightness"},
    {"disp.hwdim",   CFG_TYPE_BOOL, 1,         0,   1,         NULL,            0,  "Dim by PWM if the board can (off: scale the pixels)"},
    {"night.on",     CFG_TYPE_BOOL, 0,         0,   1,         NULL,            0,  "Night mode enabled"},
    {"night.start",  CFG_TYPE_INT,  22 * 60,   0,   24 * 60 - 1, NULL,          0,  "Night start, minutes after midnight"},
    {"night.end",    CFG_TYPE_INT,  7 * 60,    0,   24 * 60 - 1, NULL,          0,  "Night end, minutes after midnight"},
    {"night.bright", CFG_TYPE_INT,  51,        0,   255,       NULL,            0,  "Display brightness at night"},
    {"night.led",    CFG_TYPE_INT,  26,        0,   255,       NULL,            0,  "Backlight brightness at night"},
    {"led.mode",     CFG_TYPE_INT,  1,         0,   4,         NULL,            0,  "Backlight: 0 off, 1 constant, 2 rainbow, 3 pulse, 4 breath"},
    {"led.bright",   CFG_TYPE_INT,  128,       0,   255,       NULL,            0,  "Backlight brightness"},
    {"led.color",    CFG_TYPE_INT,  0xFF6000,  0,   0xFFFFFF,  NULL,            0,  "Backlight colour 0xRRGGBB"},
    {"menu.style",   CFG_TYPE_INT,  1,         0,   1,         NULL,            0,  "On-device menu: 0 text strip, 1 tiles"},
    {"menu.color",   CFG_TYPE_INT,  0xFFA030,  0,   0xFFFFFF,  NULL,            0,  "Menu text colour 0xRRGGBB (also the face name)"},
    {"menu.dim",     CFG_TYPE_INT,  0xD08830,  0,   0xFFFFFF,  NULL,            0,  "Menu secondary text: hints, other entries"},
    {"menu.edit",    CFG_TYPE_INT,  0xFFFFFF,  0,   0xFFFFFF,  NULL,            0,  "Menu colour of the value being changed"},
    {"menu.blink",   CFG_TYPE_INT,  500,       0,   2000,      NULL,            0,  "Blink period of the field being changed, ms (0: no blinking)"},
    {"menu.timeout", CFG_TYPE_INT,  30,        5,   600,       NULL,            0,  "Leave the menu after this many seconds without input"},
    {"clock.namems", CFG_TYPE_INT,  2500,      0,   10000,     NULL,            0,  "Show the face name this long after a face change, ms (0: off)"},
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
