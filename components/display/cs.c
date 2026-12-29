// SPDX-License-Identifier: GPL-3.0-or-later
// Chip-select backends: one GPIO per digit, a 74HC595 shift register, or the I2C IO expander of
// the MarvelTubes Mini (which also resets the panels and sets their brightness).

#include "cs.h"

#include "cs_bits.h"
#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "i2cbus.h"

static const char *TAG = "cs";

// MarvelTubes Mini expander registers (from v1, src/ChipSelect.cpp)
#define EXP_REG_CS     0x00 // one active-low CS line per digit
#define EXP_REG_CTRL   0x01 // bit 1: panel reset (active low)
#define EXP_REG_DIM    0x02 // panel brightness 0..255
#define EXP_I2C_HZ     100000
#define EXP_CTRL_RUN   0xFE
#define EXP_CTRL_RESET 0xFC

static const board_profile_t *s_board;
static i2c_master_dev_handle_t s_expander;

static esp_err_t gpio_select(uint8_t mask)
{
    const board_cs_t *cs = &s_board->cs;
    for (int d = 0; d < BOARD_NUM_DIGITS; d++) {
        bool active = mask & (1u << d);
        ESP_RETURN_ON_ERROR(gpio_set_level(cs->pins[d], active != cs->active_low), TAG, "level");
    }
    return ESP_OK;
}

static esp_err_t hc595_select(uint8_t mask)
{
    const board_cs_t *cs = &s_board->cs;
    uint8_t byte = cs_hc595_byte(mask, s_board->digits_reversed);
    gpio_set_level(cs->latch, 0);
    for (int i = 0; i < 8; i++) { // LSB first
        gpio_set_level(cs->data, (byte >> i) & 1);
        gpio_set_level(cs->clock, 1);
        gpio_set_level(cs->clock, 0);
    }
    gpio_set_level(cs->latch, 1);
    return ESP_OK;
}

static esp_err_t expander_write(uint8_t reg, uint8_t value)
{
    return i2cbus_write_reg(s_expander, reg, &value, 1);
}

static esp_err_t outputs(const int8_t *pins, size_t n)
{
    uint64_t mask = 0;
    for (size_t i = 0; i < n; i++) {
        if (pins[i] != BOARD_PIN_NONE) {
            mask |= 1ULL << pins[i];
            gpio_reset_pin(pins[i]); // detach from any previous function
        }
    }
    gpio_config_t io = {.pin_bit_mask = mask, .mode = GPIO_MODE_OUTPUT};
    return mask ? gpio_config(&io) : ESP_OK;
}

static esp_err_t expander_init(const board_cs_t *cs)
{
    ESP_RETURN_ON_ERROR(i2cbus_add_device(cs->sda, cs->scl, cs->i2c_addr, EXP_I2C_HZ, &s_expander),
                        TAG, "IO expander at 0x%02x", cs->i2c_addr);
    ESP_RETURN_ON_ERROR(expander_write(EXP_REG_DIM, 0), TAG, "dim"); // dark until set
    // panel reset as v1 does it: run, reset, run
    ESP_RETURN_ON_ERROR(expander_write(EXP_REG_CTRL, EXP_CTRL_RUN), TAG, "ctrl");
    vTaskDelay(pdMS_TO_TICKS(90));
    ESP_RETURN_ON_ERROR(expander_write(EXP_REG_CTRL, EXP_CTRL_RESET), TAG, "ctrl");
    vTaskDelay(pdMS_TO_TICKS(90));
    ESP_RETURN_ON_ERROR(expander_write(EXP_REG_CTRL, EXP_CTRL_RUN), TAG, "ctrl");
    vTaskDelay(pdMS_TO_TICKS(100));
    ESP_LOGI(TAG, "IO expander at 0x%02x ready", cs->i2c_addr);
    return ESP_OK;
}

esp_err_t cs_init(const board_profile_t *board)
{
    ESP_RETURN_ON_FALSE(board, ESP_ERR_INVALID_ARG, TAG, "no board");
    const board_cs_t *cs = &board->cs;
    switch (cs->backend) {
        case BOARD_CS_GPIO:
            ESP_RETURN_ON_ERROR(outputs(cs->pins, BOARD_NUM_DIGITS), TAG, "gpio");
            break;
        case BOARD_CS_HC595: {
            const int8_t pins[] = {cs->data, cs->clock, cs->latch, cs->oe, cs->mr};
            ESP_RETURN_ON_ERROR(outputs(pins, sizeof(pins)), TAG, "gpio");
            if (cs->oe != BOARD_PIN_NONE) {
                gpio_set_level(cs->oe, 0); // outputs enabled
            }
            if (cs->mr != BOARD_PIN_NONE) {
                gpio_set_level(cs->mr, 1); // not in reset
            }
            gpio_set_level(cs->clock, 0);
            break;
        }
        case BOARD_CS_I2C_EXPANDER:
            ESP_RETURN_ON_ERROR(expander_init(cs), TAG, "expander");
            break;
        default:
            return ESP_ERR_NOT_SUPPORTED;
    }
    s_board = board;
    return cs_select(0);
}

esp_err_t cs_select(uint8_t mask)
{
    ESP_RETURN_ON_FALSE(s_board, ESP_ERR_INVALID_STATE, TAG, "not initialised");
    switch (s_board->cs.backend) {
        case BOARD_CS_GPIO:
            return gpio_select(mask);
        case BOARD_CS_HC595:
            return hc595_select(mask);
        case BOARD_CS_I2C_EXPANDER:
            return expander_write(EXP_REG_CS, cs_expander_value(mask));
    }
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t cs_set_brightness(uint8_t level)
{
    ESP_RETURN_ON_FALSE(s_expander, ESP_ERR_NOT_SUPPORTED, TAG, "no expander");
    return expander_write(EXP_REG_DIM, level);
}
