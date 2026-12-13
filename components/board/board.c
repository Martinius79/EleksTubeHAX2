// SPDX-License-Identifier: GPL-3.0-or-later
// Board profile table, validation and selection logic (host-testable, no hardware access).

#include "board.h"

#include <stdio.h>
#include <string.h>

#include "sdkconfig.h"

#define NONE BOARD_PIN_NONE

// Every pin field must be set: an omitted one would be 0, which is GPIO0. The macros below fill
// the fields of the parts a board does not have with NONE.
#define NO_PINS6 {NONE, NONE, NONE, NONE, NONE, NONE}
#define CS_GPIO(...)                                                                               \
    {.backend = BOARD_CS_GPIO,                                                                     \
     .active_low = true,                                                                           \
     .pins = {__VA_ARGS__},                                                                        \
     .data = NONE,                                                                                 \
     .clock = NONE,                                                                                \
     .latch = NONE,                                                                                \
     .oe = NONE,                                                                                   \
     .mr = NONE,                                                                                   \
     .sda = NONE,                                                                                  \
     .scl = NONE}
#define CS_HC595(data_, clock_, latch_, oe_, mr_)                                                  \
    {.backend = BOARD_CS_HC595,                                                                    \
     .pins = NO_PINS6,                                                                             \
     .data = (data_),                                                                              \
     .clock = (clock_),                                                                            \
     .latch = (latch_),                                                                            \
     .oe = (oe_),                                                                                  \
     .mr = (mr_),                                                                                  \
     .sda = NONE,                                                                                  \
     .scl = NONE}
#define CS_EXPANDER(sda_, scl_, addr_)                                                             \
    {.backend = BOARD_CS_I2C_EXPANDER,                                                             \
     .pins = NO_PINS6,                                                                             \
     .data = NONE,                                                                                 \
     .clock = NONE,                                                                                \
     .latch = NONE,                                                                                \
     .oe = NONE,                                                                                   \
     .mr = NONE,                                                                                   \
     .sda = (sda_),                                                                                \
     .scl = (scl_),                                                                                \
     .i2c_addr = (addr_)}
#define BUTTONS(left_, mode_, right_, power_)                                                      \
    {.type = BOARD_INPUT_BUTTONS,                                                                  \
     .left = (left_),                                                                              \
     .mode = (mode_),                                                                              \
     .right = (right_),                                                                            \
     .power = (power_),                                                                            \
     .sda = NONE,                                                                                  \
     .scl = NONE,                                                                                  \
     .irq = NONE}
#define RTC_NONE {.type = BOARD_RTC_NONE, .pin_a = NONE, .pin_b = NONE, .pin_c = NONE}
#define RTC_I2C(type_, scl_, sda_)                                                                 \
    {.type = (type_), .pin_a = (scl_), .pin_b = (sda_), .pin_c = NONE}

// The 135x240 ST7789 panels of all clocks: v1's TFT_eSPI uses the same settings for every one
// of them (CGRAM_OFFSET: visible area at (52, 40), BGR; INVON; SPI mode 3 without CS line).
#define PANEL_ST7789_135x240                                                                       \
    {.type = BOARD_PANEL_ST7789,                                                                   \
     .width = 135,                                                                                 \
     .height = 240,                                                                                \
     .x_offset = 52,                                                                               \
     .y_offset = 40,                                                                               \
     .bgr = true,                                                                                  \
     .invert = true,                                                                               \
     .spi_mode = 3}

// clang-format off
static const board_profile_t s_profiles[] = {
    {
        // Values from EleksTubeHAX v1 (include/GLOBAL_DEFINES.h, src/ChipSelect.cpp).
        .id = "ipstube_gen1",
        .name = "IPSTube H401/H402 (Gen1, ESP32)",
        .device = "IPSTube", .vendor = "IPSTube", .model = "IPSTube Tube Clock",
        .chip = BOARD_CHIP_ESP32,
        // Verified on hardware: BGR order, visible area at (52, 40) in the controller RAM.
        // (v1's TFT_eSPI sets CGRAM_OFFSET, and with it BGR, for every 135x240 panel - the
        // commented-out define in GLOBAL_DEFINES.h has no effect.) SPI mode 3 as in TFT_eSPI.
        .panel = PANEL_ST7789_135x240,
        .spi = {.mosi = 32, .sclk = 33, .dc = 25, .rst = 26, .freq_hz = 40000000},
        .cs = CS_GPIO(15, 2, 27, 14, 12, 13),
        // Q1 transistor: GPIO4 low = panels on; PWM dims in hardware. Boards without Q1
        // ignore the pin (always on): setting disp.hwdim off switches to software dimming.
        .dim = {.mode = BOARD_DIM_PWM, .pin = 4, .active_low = true, .pwm_freq_hz = 20000,
                .optional = true},
        .leds = {.pin = 5, .count = 6}, // 34 with the optional LED stripe (setting led.count)
        .input = {.type = BOARD_INPUT_ONE_BUTTON, .left = NONE, .mode = 0, .right = NONE,
                  .power = NONE, .sda = NONE, .scl = NONE, .irq = NONE},
        .rtc = {.type = BOARD_RTC_DS1302, .pin_a = 22, .pin_b = 19, .pin_c = 21},
        .buzzer = NONE,
        .digits_reversed = false,
    },
    {
        // P7.10: ESP32-S3 IPSTube (v1 env IPSTUBE_GEN3). No RTC chip: time from NTP only.
        .id = "ipstube_s3",
        .name = "IPSTube S3 (ESP32-S3)",
        .device = "IPSTube-Gen3", .vendor = "IPSTube", .model = "IPSTube Gen3 Clock",
        .chip = BOARD_CHIP_ESP32S3,
        .panel = PANEL_ST7789_135x240,
        .spi = {.mosi = 6, .sclk = 7, .dc = 5, .rst = 4, .freq_hz = 40000000},
        .cs = CS_GPIO(3, 8, 18, 17, 16, 15),
        .dim = {.mode = BOARD_DIM_PWM, .pin = 9, .active_low = true, .pwm_freq_hz = 20000},
        .leds = {.pin = 42, .count = 6},
        .input = {.type = BOARD_INPUT_ONE_BUTTON, .left = NONE, .mode = 0, .right = NONE,
                  .power = NONE, .sda = NONE, .scl = NONE, .irq = NONE},
        .rtc = RTC_NONE,
        .buzzer = NONE,
    },
    {
        // P7.1: original EleksTube IPS (2021/22). Panels switched by a MOSFET (active high),
        // no hardware dimming: PWM restarts the panel controllers all the time, they flicker above
        // 90 % and stay dark below (tried on the owner's clock, 2026-12-13).
        .id = "elekstube",
        .name = "EleksTube IPS (original)",
        .device = "EleksTube", .vendor = "EleksMaker", .model = "EleksTube IPS Tube Clock",
        .chip = BOARD_CHIP_ESP32,
        .panel = PANEL_ST7789_135x240,
        .spi = {.mosi = 23, .sclk = 18, .dc = 25, .rst = 26, .freq_hz = 40000000},
        .cs = CS_HC595(14, 16, 17, NONE, NONE),
        .dim = {.mode = BOARD_DIM_SWITCH, .pin = 27, .active_low = false, .no_pwm = true},
        .leds = {.pin = 12, .count = 6},
        .input = BUTTONS(33, 32, 35, 34),
        .rtc = RTC_I2C(BOARD_RTC_DS3231, 22, 21),
        .buzzer = NONE,
    },
    {
        // P7.2: EleksTube Gen2 (Classic / PRO / PR1 / PR2 since 2022, ESP32-PICO-D4): like the
        // original, but the shift register clock and latch moved to GPIO9 / 10. On the owner's
        // clock the enable pin has no effect on the panel backlight (2026-12-13): no PWM, "off"
        // is a black image. Still switched, other revisions may have the transistor.
        .id = "elekstube_gen2",
        .name = "EleksTube IPS Gen2 (Classic, PRO, PR1, PR2)",
        .device = "EleksTubeG2", .vendor = "EleksMaker",
        .model = "EleksTube IPS Tube Clock - Gen2",
        .chip = BOARD_CHIP_ESP32,
        .pico_d4 = true,
        .panel = PANEL_ST7789_135x240,
        .spi = {.mosi = 23, .sclk = 18, .dc = 25, .rst = 26, .freq_hz = 40000000},
        .cs = CS_HC595(14, 9, 10, NONE, NONE),
        .dim = {.mode = BOARD_DIM_SWITCH, .pin = 27, .active_low = false, .no_pwm = true},
        .leds = {.pin = 12, .count = 6},
        .input = BUTTONS(33, 32, 35, 34),
        .rtc = RTC_I2C(BOARD_RTC_DS3231, 22, 21),
        .buzzer = NONE,
    },
    {
        // P7.3: PunkCyber / RGB Glow Tube / PCBway: the EleksTube board with mirrored digits.
        .id = "punkcyber",
        .name = "PunkCyber / RGB Glow Tube",
        .device = "PunkCyber", .vendor = "PunkCyber", .model = "PunkCyber IPS Tube Clock",
        .chip = BOARD_CHIP_ESP32,
        .panel = PANEL_ST7789_135x240,
        .spi = {.mosi = 23, .sclk = 18, .dc = 25, .rst = 26, .freq_hz = 40000000},
        .cs = CS_HC595(14, 16, 17, NONE, NONE),
        .dim = {.mode = BOARD_DIM_SWITCH, .pin = 27, .active_low = false, .no_pwm = true},
        .leds = {.pin = 12, .count = 6},
        .input = BUTTONS(33, 32, 35, 34),
        .rtc = RTC_I2C(BOARD_RTC_DS3231, 22, 21),
        .buzzer = NONE,
        .digits_reversed = true,
    },
    {
        // P7.4: NovelLife SE: no buttons, an APDS-9960 gesture sensor (first I2C bus, interrupt
        // on GPIO5), RX8025T RTC on a second I2C bus, buzzer. Panels switched by a MOSFET.
        .id = "novellife_se",
        .name = "NovelLife SE",
        .device = "NovelLife", .vendor = "NovelLife", .model = "NovelLife SE Tube Clock",
        .chip = BOARD_CHIP_ESP32,
        .panel = PANEL_ST7789_135x240,
        .spi = {.mosi = 23, .sclk = 18, .dc = 25, .rst = 26, .freq_hz = 40000000},
        .cs = CS_HC595(14, 13, 15, NONE, NONE),
        .dim = {.mode = BOARD_DIM_SWITCH, .pin = 4, .active_low = false},
        .leds = {.pin = 12, .count = 6},
        .input = {.type = BOARD_INPUT_GESTURE, .left = NONE, .mode = NONE, .right = NONE,
                  .power = NONE, .sda = 21, .scl = 22, .irq = 5},
        .rtc = RTC_I2C(BOARD_RTC_RX8025T, 32, 33),
        .buzzer = 19,
    },
    {
        // P7.5: DEsign: small 80x160 ST7735S panels (red tab: visible area at (24, 0), BGR, no
        // inversion), direct CS lines, capacitive touch rings left / right, DS3231, buzzer.
        // GPIO15 only switches the panels' LEDA, so PWM on it dims them (tried on the clock).
        .id = "design",
        .name = "DEsign (touch rings, 80x160)",
        .device = "D-Esign", .vendor = "D-Esign", .model = "D-Esign IPS Tube Clock",
        .chip = BOARD_CHIP_ESP32,
        .panel = {.type = BOARD_PANEL_ST7735, .width = 80, .height = 160, .x_offset = 24,
                  .y_offset = 0, .bgr = true, .invert = false, .spi_mode = 0},
        .spi = {.mosi = 13, .sclk = 2, .dc = 16, .rst = 4, .freq_hz = 27000000},
        .cs = CS_GPIO(25, 26, 12, 14, 18, 17),
        .dim = {.mode = BOARD_DIM_PWM, .pin = 15, .active_low = true, .pwm_freq_hz = 20000},
        .leds = {.pin = 19, .count = 6},
        .input = {.type = BOARD_INPUT_TOUCH, .left = 32, .mode = NONE, .right = 33,
                  .power = NONE, .sda = NONE, .scl = NONE, .irq = NONE},
        .rtc = RTC_I2C(BOARD_RTC_DS3231, 22, 23),
        .buzzer = 21,
    },
    {
        // P7.11: BeFunS HG6 (PCB F-V2024-V6.2, ESP32-D0WD, 8 MB DIO flash, PSRAM on GPIO16/17):
        // ST7735 80x160 red tab like the DEsign (TFT_eSPI REDTAB160x80 without an explicit
        // colour order means BGR), direct CS lines, hard-wired backlight (software dimming only),
        // three buttons (no power button; GPIO35/36 are input-only with external pull-ups),
        // XL1307 (DS1307 clone) RTC, buzzer pulled low by its coil. Pins measured for v1.
        .id = "befuns_hg6",
        .name = "BeFunS HG6 (80x160)",
        .device = "BeFunS-HG6", .vendor = "BeFunS", .model = "BeFunS HG6 IPS Tube Clock",
        .chip = BOARD_CHIP_ESP32,
        .panel = {.type = BOARD_PANEL_ST7735, .width = 80, .height = 160, .x_offset = 24,
                  .y_offset = 0, .bgr = true, .invert = false, .spi_mode = 0},
        .spi = {.mosi = 23, .sclk = 18, .dc = 25, .rst = 26, .freq_hz = 20000000},
        .cs = CS_GPIO(33, 27, 14, 5, 15, 13), // K6 (right) .. K1 (left)
        .dim = {.mode = BOARD_DIM_NONE, .pin = NONE},
        .leds = {.pin = 12, .count = 6},
        .input = BUTTONS(36, 35, 32, NONE),
        .rtc = RTC_I2C(BOARD_RTC_DS1307, 22, 21),
        .buzzer = 19,
    },
    {
        // P7.6: Xunfeng (ESP32-S2): shift register with output enable (GPIO14, low) and master
        // reset (GPIO17, high), mirrored digits, panels switched by a MOSFET.
        .id = "xunfeng",
        .name = "Xunfeng (ESP32-S2)",
        .device = "Xunfeng", .vendor = "Xunfeng", .model = "Xunfeng IPS Tube Clock",
        .chip = BOARD_CHIP_ESP32S2,
        .panel = PANEL_ST7789_135x240,
        .spi = {.mosi = 9, .sclk = 10, .dc = 11, .rst = 12, .freq_hz = 40000000},
        .cs = CS_HC595(13, 16, 15, 14, 17),
        .dim = {.mode = BOARD_DIM_SWITCH, .pin = 21, .active_low = false},
        .leds = {.pin = 38, .count = 6},
        .input = BUTTONS(7, 6, 5, 4),
        .rtc = RTC_I2C(BOARD_RTC_DS3231, 33, 34),
        .buzzer = NONE,
        .digits_reversed = true,
    },
    {
        // P7.7: MarvelTubes (ESP32-S2, 16 MB): direct CS lines, PWM dimming (active low),
        // RX8025T-compatible RTC. v1 found SPI working only at 20 MHz.
        .id = "marveltubes",
        .name = "MarvelTubes (ESP32-S2)",
        .device = "MarvelTubes", .vendor = "MarvelTubes", .model = "MarvelTubes IPS Tube Clock",
        .chip = BOARD_CHIP_ESP32S2,
        .panel = PANEL_ST7789_135x240,
        .spi = {.mosi = 40, .sclk = 39, .dc = 41, .rst = 42, .freq_hz = 20000000},
        .cs = CS_GPIO(15, 33, 34, 35, 36, 37),
        .dim = {.mode = BOARD_DIM_PWM, .pin = 19, .active_low = true, .pwm_freq_hz = 20000},
        .leds = {.pin = 38, .count = 6},
        .input = BUTTONS(13, 12, 11, 10),
        .rtc = RTC_I2C(BOARD_RTC_RX8025T, 20, 21),
        .buzzer = NONE,
    },
    {
        // P7.8: MarvelTubes Gen2 (ESP32, 16 MB): no RTC, SPI 20 MHz, PWM dimming (active low).
        .id = "marveltubes_gen2",
        .name = "MarvelTubes Gen2 (ESP32)",
        .device = "MarvelTubesG2", .vendor = "MarvelTubes",
        .model = "MarvelTubes IPS Tube Clock - Gen2",
        .chip = BOARD_CHIP_ESP32,
        .panel = PANEL_ST7789_135x240,
        .spi = {.mosi = 18, .sclk = 16, .dc = 21, .rst = 23, .freq_hz = 20000000},
        .cs = CS_GPIO(14, 27, 17, 5, 19, 22),
        .dim = {.mode = BOARD_DIM_PWM, .pin = 26, .active_low = true, .pwm_freq_hz = 20000},
        .leds = {.pin = 4, .count = 6},
        .input = BUTTONS(35, 34, 39, 36),
        .rtc = RTC_NONE,
        .buzzer = NONE,
    },
    {
        // P7.9: MarvelTubes Mini (ESP32-C3, native USB): 80x160 ST7735 (green tab: visible
        // area at (26, 1), BGR, inverted); chip selects, panel reset and brightness through an
        // I2C IO expander at 0x19. No RTC.
        .id = "marveltubes_mini",
        .name = "MarvelTubes Mini (ESP32-C3, 80x160)",
        .device = "MarvelTubes Mini", .vendor = "MarvelTubes",
        .model = "MarvelTubes Mini IPS Tube Clock",
        .chip = BOARD_CHIP_ESP32C3,
        .panel = {.type = BOARD_PANEL_ST7735, .width = 80, .height = 160, .x_offset = 26,
                  .y_offset = 1, .bgr = true, .invert = true, .spi_mode = 0},
        .spi = {.mosi = 8, .sclk = 7, .dc = 10, .rst = NONE, .freq_hz = 10000000},
        .cs = CS_EXPANDER(3, 4, 0x19),
        .dim = {.mode = BOARD_DIM_I2C_EXPANDER, .pin = NONE},
        .leds = {.pin = 6, .count = 6},
        .input = BUTTONS(9, 0, 1, 2),
        .rtc = RTC_NONE,
        .buzzer = NONE, // GPIO5 per v1, never driven there - not used until confirmed
    },
};
// clang-format on

size_t board_profile_count(void)
{
    return sizeof(s_profiles) / sizeof(s_profiles[0]);
}

const board_profile_t *board_profile_at(size_t index)
{
    return index < board_profile_count() ? &s_profiles[index] : NULL;
}

const board_profile_t *board_find(const char *id)
{
    if (!id || !*id) {
        return NULL;
    }
    for (size_t i = 0; i < board_profile_count(); i++) {
        if (strcmp(s_profiles[i].id, id) == 0) {
            return &s_profiles[i];
        }
    }
    return NULL;
}

board_chip_t board_current_chip(void)
{
#if CONFIG_IDF_TARGET_ESP32S2
    return BOARD_CHIP_ESP32S2;
#elif CONFIG_IDF_TARGET_ESP32S3
    return BOARD_CHIP_ESP32S3;
#elif CONFIG_IDF_TARGET_ESP32C3
    return BOARD_CHIP_ESP32C3;
#else
    return BOARD_CHIP_ESP32; // also the linux host build
#endif
}

const char *board_chip_name(board_chip_t chip)
{
    switch (chip) {
        case BOARD_CHIP_ESP32:
            return "esp32";
        case BOARD_CHIP_ESP32S2:
            return "esp32s2";
        case BOARD_CHIP_ESP32S3:
            return "esp32s3";
        case BOARD_CHIP_ESP32C3:
            return "esp32c3";
    }
    return "?";
}

// --- validation ------------------------------------------------------------------------------

typedef struct {
    int8_t pin;
    const char *role;
    bool output;     // must be able to drive the pin
    const char *bus; // pins may be shared only between roles of the same bus (e.g. "i2c_sda")
} pin_use_t;

/** Pin exists on the chip and is not reserved for the SPI flash. */
static bool pin_usable(board_chip_t chip, bool pico_d4, int pin)
{
    switch (chip) {
        case BOARD_CHIP_ESP32:
            if (pin < 0 || pin > 39 || pin == 20 || pin == 24 || (pin >= 28 && pin <= 31)) {
                return false;
            }
            if (pico_d4) { // in-package flash: GPIO6-8, 11, 16, 17
                return !((pin >= 6 && pin <= 8) || pin == 11 || pin == 16 || pin == 17);
            }
            return !(pin >= 6 && pin <= 11); // flash
        case BOARD_CHIP_ESP32S2:
            return pin >= 0 && pin <= 46 && !(pin >= 22 && pin <= 25) && !(pin >= 26 && pin <= 32);
        case BOARD_CHIP_ESP32S3:
            return pin >= 0 && pin <= 48 && !(pin >= 22 && pin <= 25) && !(pin >= 26 && pin <= 32);
        case BOARD_CHIP_ESP32C3:
            return pin >= 0 && pin <= 21 && !(pin >= 12 && pin <= 17); // flash
    }
    return false;
}

static bool pin_input_only(board_chip_t chip, int pin)
{
    return (chip == BOARD_CHIP_ESP32 && pin >= 34 && pin <= 39) ||
           (chip == BOARD_CHIP_ESP32S2 && pin == 46);
}

static size_t collect_pins(const board_profile_t *p, pin_use_t *u, size_t max)
{
    size_t n = 0;
#define ADD(pin_, role_, out_, bus_)                                                               \
    do {                                                                                           \
        if ((pin_) != NONE && n < max) {                                                           \
            u[n++] = (pin_use_t){(pin_), (role_), (out_), (bus_)};                                 \
        }                                                                                          \
    } while (0)
    static const char *const cs_names[BOARD_NUM_DIGITS] = {"cs0", "cs1", "cs2",
                                                           "cs3", "cs4", "cs5"};
    ADD(p->spi.mosi, "spi.mosi", true, NULL);
    ADD(p->spi.sclk, "spi.sclk", true, NULL);
    ADD(p->spi.dc, "spi.dc", true, NULL);
    ADD(p->spi.rst, "spi.rst", true, NULL);
    switch (p->cs.backend) {
        case BOARD_CS_GPIO:
            for (int i = 0; i < BOARD_NUM_DIGITS; i++) {
                ADD(p->cs.pins[i], cs_names[i], true, NULL);
            }
            break;
        case BOARD_CS_HC595:
            ADD(p->cs.data, "cs.data", true, NULL);
            ADD(p->cs.clock, "cs.clock", true, NULL);
            ADD(p->cs.latch, "cs.latch", true, NULL);
            ADD(p->cs.oe, "cs.oe", true, NULL);
            ADD(p->cs.mr, "cs.mr", true, NULL);
            break;
        case BOARD_CS_I2C_EXPANDER:
            ADD(p->cs.sda, "cs.sda", true, "i2c_sda");
            ADD(p->cs.scl, "cs.scl", true, "i2c_scl");
            break;
    }
    ADD(p->dim.pin, "dim.pin", true, NULL);
    ADD(p->leds.pin, "leds.pin", true, NULL);
    ADD(p->input.left, "input.left", false, NULL);
    ADD(p->input.mode, "input.mode", false, NULL);
    ADD(p->input.right, "input.right", false, NULL);
    ADD(p->input.power, "input.power", false, NULL);
    if (p->input.type == BOARD_INPUT_GESTURE) {
        ADD(p->input.sda, "input.sda", true, "i2c_sda");
        ADD(p->input.scl, "input.scl", true, "i2c_scl");
        ADD(p->input.irq, "input.irq", false, NULL);
    }
    switch (p->rtc.type) {
        case BOARD_RTC_NONE:
            break;
        case BOARD_RTC_DS1302:
            ADD(p->rtc.pin_a, "rtc.sclk", true, NULL);
            ADD(p->rtc.pin_b, "rtc.io", true, NULL);
            ADD(p->rtc.pin_c, "rtc.ce", true, NULL);
            break;
        case BOARD_RTC_DS3231:
        case BOARD_RTC_RX8025T:
        case BOARD_RTC_DS1307:
            ADD(p->rtc.pin_a, "rtc.scl", true, "i2c_scl");
            ADD(p->rtc.pin_b, "rtc.sda", true, "i2c_sda");
            break;
    }
    ADD(p->buzzer, "buzzer", true, NULL);
#undef ADD
    return n;
}

#define FAIL(...)                                                                                  \
    do {                                                                                           \
        if (msg && msg_size) {                                                                     \
            snprintf(msg, msg_size, __VA_ARGS__);                                                  \
        }                                                                                          \
        return ESP_ERR_INVALID_ARG;                                                                \
    } while (0)

esp_err_t board_validate(const board_profile_t *p, char *msg, size_t msg_size)
{
    if (!p || !p->id || !*p->id || strlen(p->id) >= BOARD_ID_MAX_LEN || !p->name) {
        FAIL("missing or too long id/name");
    }
    if (!p->device || !*p->device || !p->vendor || !p->model) {
        FAIL("missing device/vendor/model name");
    }
    if (p->panel.width == 0 || p->panel.height == 0 || p->panel.spi_mode > 3) {
        FAIL("bad panel geometry or SPI mode");
    }
    if (p->spi.freq_hz == 0 || p->spi.freq_hz > 80000000) {
        FAIL("bad SPI frequency");
    }
    if (p->spi.mosi == NONE || p->spi.sclk == NONE || p->spi.dc == NONE) {
        FAIL("SPI needs mosi, sclk and dc");
    }
    if (p->cs.backend == BOARD_CS_GPIO) {
        for (int i = 0; i < BOARD_NUM_DIGITS; i++) {
            if (p->cs.pins[i] == NONE) {
                FAIL("cs%d missing", i);
            }
        }
    } else if (p->cs.backend == BOARD_CS_HC595 &&
               (p->cs.data == NONE || p->cs.clock == NONE || p->cs.latch == NONE)) {
        FAIL("hc595 needs data, clock and latch");
    } else if (p->cs.backend == BOARD_CS_I2C_EXPANDER &&
               (p->cs.sda == NONE || p->cs.scl == NONE || p->cs.i2c_addr == 0)) {
        FAIL("i2c expander needs sda, scl and address");
    }
    if ((p->dim.mode == BOARD_DIM_SWITCH || p->dim.mode == BOARD_DIM_PWM) && p->dim.pin == NONE) {
        FAIL("dimming mode needs dim.pin");
    }
    if (p->dim.mode == BOARD_DIM_PWM && p->dim.pwm_freq_hz == 0) {
        FAIL("PWM dimming needs a frequency");
    }
    if (p->leds.count > 0 && p->leds.pin == NONE) {
        FAIL("leds need a pin");
    }
    if (p->input.type == BOARD_INPUT_ONE_BUTTON && p->input.mode == NONE) {
        FAIL("one-button input needs input.mode");
    }
    if (p->input.type == BOARD_INPUT_GESTURE && (p->input.sda == NONE || p->input.scl == NONE)) {
        FAIL("gesture input needs sda and scl");
    }
    if (p->input.type == BOARD_INPUT_TOUCH && p->input.left == NONE && p->input.right == NONE) {
        FAIL("touch input needs a pad");
    }
    if (p->dim.mode == BOARD_DIM_I2C_EXPANDER && p->cs.backend != BOARD_CS_I2C_EXPANDER) {
        FAIL("expander dimming needs the expander CS backend");
    }

    pin_use_t uses[32];
    size_t n = collect_pins(p, uses, sizeof(uses) / sizeof(uses[0]));
    for (size_t i = 0; i < n; i++) {
        if (!pin_usable(p->chip, p->pico_d4, uses[i].pin)) {
            FAIL("%s: GPIO%d not usable on %s", uses[i].role, uses[i].pin,
                 board_chip_name(p->chip));
        }
        if (uses[i].output && pin_input_only(p->chip, uses[i].pin)) {
            FAIL("%s: GPIO%d is input-only", uses[i].role, uses[i].pin);
        }
        for (size_t j = 0; j < i; j++) {
            bool shared_bus = uses[i].bus && uses[j].bus && strcmp(uses[i].bus, uses[j].bus) == 0;
            if (uses[i].pin == uses[j].pin && !shared_bus) {
                FAIL("GPIO%d used twice (%s, %s)", uses[i].pin, uses[j].role, uses[i].role);
            }
        }
    }
    return ESP_OK;
}

static const board_profile_t *usable(const char *id, board_chip_t chip)
{
    const board_profile_t *p = board_find(id);
    return p && p->chip == chip && board_validate(p, NULL, 0) == ESP_OK ? p : NULL;
}

const board_profile_t *board_resolve(const char *stored_id, const char *default_id,
                                     board_chip_t chip)
{
    const board_profile_t *p = usable(stored_id, chip);
    return p ? p : usable(default_id, chip);
}
