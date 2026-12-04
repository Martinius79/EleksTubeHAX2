// SPDX-License-Identifier: GPL-3.0-or-later
// Button driver: polls the board's buttons (active low, with pull-up) and runs the gesture
// recognition per button. Gesture and touch inputs (NovelLife, DEsign) follow in Phase 7.

#include "input.h"
#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "input";

#define POLL_MS 10

static struct {
    int8_t pins[INPUT_BTN_COUNT];
    input_gesture_t gestures[INPUT_BTN_COUNT];
    input_handler_t handler;
    void *arg;
    volatile uint8_t max_clicks; // requested by input_set_max_clicks(), 0 = no change
    volatile uint32_t held_ms[INPUT_BTN_COUNT];
} s;

static void input_task(void *unused)
{
    input_event_t ev[4];
    char text[32];
    for (;;) {
        uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
        uint8_t max_clicks = s.max_clicks;
        for (int b = 0; b < INPUT_BTN_COUNT; b++) {
            if (s.pins[b] == BOARD_PIN_NONE) {
                continue;
            }
            if (max_clicks && s.gestures[b].state == G_IDLE) {
                input_gesture_set_max_clicks(&s.gestures[b], max_clicks);
            }
            bool pressed = gpio_get_level(s.pins[b]) == 0;
            int n = input_gesture_update(&s.gestures[b], pressed, now, ev, 4);
            s.held_ms[b] = input_gesture_held_ms(&s.gestures[b], now);
            for (int i = 0; i < n; i++) {
                ESP_LOGD(TAG, "%s", input_event_str(&ev[i], text, sizeof(text)));
                s.handler(&ev[i], s.arg);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}

void input_set_max_clicks(uint8_t max_clicks)
{
    s.max_clicks = max_clicks; // applied by the input task to every idle gesture
}

uint32_t input_held_ms(input_button_t button)
{
    return button < INPUT_BTN_COUNT ? s.held_ms[button] : 0;
}

esp_err_t input_start(const board_profile_t *board, const input_timing_t *timing,
                      input_handler_t handler, void *arg)
{
    ESP_RETURN_ON_FALSE(board && handler, ESP_ERR_INVALID_ARG, TAG, "args");
    const board_input_t *in = &board->input;
    if (in->type != BOARD_INPUT_BUTTONS && in->type != BOARD_INPUT_ONE_BUTTON) {
        ESP_LOGW(TAG, "input type %d not implemented yet", in->type);
        return ESP_ERR_NOT_SUPPORTED;
    }
    s.pins[INPUT_BTN_LEFT] = in->left;
    s.pins[INPUT_BTN_MODE] = in->mode;
    s.pins[INPUT_BTN_RIGHT] = in->right;
    s.pins[INPUT_BTN_POWER] = in->power;
    s.handler = handler;
    s.arg = arg;
    uint64_t mask = 0;
    for (int b = 0; b < INPUT_BTN_COUNT; b++) {
        input_gesture_init(&s.gestures[b], (input_button_t)b, timing);
        if (s.pins[b] != BOARD_PIN_NONE) {
            mask |= 1ULL << s.pins[b];
        }
    }
    gpio_config_t io = {
        .pin_bit_mask = mask, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "gpio");
    BaseType_t ok = xTaskCreate(input_task, "input", 3072, NULL, 5, NULL);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
