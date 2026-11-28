// SPDX-License-Identifier: GPL-3.0-or-later
// Bring-up test for P2.5/P2.6, runs once before the clock starts:
//  1. every digit shows its own solid colour (checks chip-select mapping and colour order),
//  2. the same glyph on all six panels at once, then every digit shows its digit index from the
//     active face; draw times are logged (P2.6 benchmark).
//
// Expected on a clock with the usual digit order, left to right:
//   colours: white, yellow, blue, green, red, magenta  -  numbers: 5 4 3 2 1 0

#include "display_test.h"

#include "display.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "faceview.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "display_test";

// RGB565: digit 0 (seconds ones) .. 5 (hours tens)
static const uint16_t COLORS[BOARD_NUM_DIGITS] = {0xF81F, 0xF800, 0x07E0, 0x001F, 0xFFE0, 0xFFFF};
static const char *const COLOR_NAMES[BOARD_NUM_DIGITS] = {"magenta", "red",    "green",
                                                          "blue",    "yellow", "white"};

void display_test_run(void)
{
    uint16_t w = display_width(), h = display_height();
    for (int d = 0; d < BOARD_NUM_DIGITS; d++) {
        ESP_LOGI(TAG, "digit %d (%s): %s", d,
                 d == 0   ? "seconds ones"
                 : d == 5 ? "hours tens"
                          : "-",
                 COLOR_NAMES[d]);
        display_fill(DISPLAY_DIGIT(d), 0, 0, w, h, COLORS[d]);
    }
    vTaskDelay(pdMS_TO_TICKS(3000));

    // the same glyph on all six panels at once (one transfer, all CS lines active)
    int64_t t0 = esp_timer_get_time();
    esp_err_t err = faceview_draw(DISPLAY_ALL_DIGITS, '8');
    ESP_LOGI(TAG, "all digits '8': %s in %lld us", esp_err_to_name(err), esp_timer_get_time() - t0);
    vTaskDelay(pdMS_TO_TICKS(2000));

    for (int d = 0; d < BOARD_NUM_DIGITS; d++) {
        t0 = esp_timer_get_time();
        err = faceview_draw(DISPLAY_DIGIT(d), '0' + d);
        ESP_LOGI(TAG, "digit %d: glyph '%c' %s in %lld us", d, '0' + d, esp_err_to_name(err),
                 esp_timer_get_time() - t0);
    }
    vTaskDelay(pdMS_TO_TICKS(2000));
    faceview_invalidate(); // the clock redraws everything
}
