// SPDX-License-Identifier: GPL-3.0-or-later
// Display transport for the chips: SPI via esp_lcd panel IO (no hardware CS), chip select via
// the board's CS backend, panel reset and power.

#include "display.h"

#include <string.h>

#include "cs.h"
#include "dim.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "panel.h"

static const char *TAG = "display";

#define SPI_HOST_ID SPI2_HOST
#define FILL_ROWS   16 // rows per fill transfer, a multiple of 4 (dither pattern)
#define NO_DIGITS   0

// LEDC resources of the enable pin. 8 bit: 20 kHz * 256 fits every LEDC source clock.
#define DIM_TIMER    LEDC_TIMER_0
#define DIM_CHANNEL  LEDC_CHANNEL_0
#define DIM_PWM_BITS LEDC_TIMER_8_BIT
#define DIM_PWM_HZ   20000 // boards without a frequency of their own

static struct {
    const board_profile_t *board;
    esp_lcd_panel_io_handle_t io;
    SemaphoreHandle_t done; // given when a pixel transfer has finished
    panel_io_t pio;
    bool area_open;
    bool first_write; // next area write carries RAMWR
    bool pending;     // a pixel transfer is in flight
    bool on, bright_set, allow_hw;
    bool lost; // the panels were without supply: initialise them again when switched on
    uint8_t level;
    dim_lut_t lut;   // software dimming, level 255 = off
    dim_area_t area; // of the open area: where the next pixels go
} s;

static bool on_color_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *edata,
                          void *ctx)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s.done, &woken);
    return woken == pdTRUE;
}

static esp_err_t io_tx_cmd(void *ctx, uint8_t cmd, const uint8_t *data, size_t len)
{
    return esp_lcd_panel_io_tx_param(s.io, cmd, data, len);
}

static void io_delay(void *ctx, uint32_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms ? ms : 1));
}

/** Wait for the pixel transfer in flight, if any (CS must stay until it is complete). */
static esp_err_t wait_pixels(void)
{
    if (!s.pending) {
        return ESP_OK;
    }
    s.pending = false;
    return xSemaphoreTake(s.done, pdMS_TO_TICKS(1000)) == pdTRUE ? ESP_OK : ESP_ERR_TIMEOUT;
}

/** Queue pixel bytes after the previous transfer has finished. */
static esp_err_t tx_pixels(int cmd, const uint8_t *data, size_t len)
{
    ESP_RETURN_ON_ERROR(wait_pixels(), TAG, "previous transfer");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_color(s.io, cmd, data, len), TAG, "tx_color");
    s.pending = true;
    return ESP_OK;
}

static void panel_reset(int8_t rst)
{
    if (rst == BOARD_PIN_NONE) {
        return;
    }
    gpio_set_level(rst, 1);
    vTaskDelay(pdMS_TO_TICKS(5));
    gpio_set_level(rst, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(rst, 1);
    vTaskDelay(pdMS_TO_TICKS(150));
}

/** Reset and initialise all panels (they share reset and get the sequence at the same time). */
static esp_err_t panels_start(void)
{
    panel_reset(s.board->spi.rst);
    ESP_RETURN_ON_ERROR(cs_select(DISPLAY_ALL_DIGITS), TAG, "select");
    esp_err_t err = panel_init_sequence(&s.pio, &s.board->panel);
    cs_select(NO_DIGITS);
    ESP_RETURN_ON_ERROR(err, TAG, "panel init");
    return display_fill(DISPLAY_ALL_DIGITS, 0, 0, s.board->panel.width, s.board->panel.height,
                        0x0000);
}

/** The enable pin gets LEDC on every board: a plain switch uses duty 0 or 100 %. */
static esp_err_t dim_pin_init(const board_dim_t *dim)
{
    if (dim->pin == BOARD_PIN_NONE) {
        return ESP_OK;
    }
    ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = DIM_PWM_BITS,
        .timer_num = DIM_TIMER,
        .freq_hz = dim->pwm_freq_hz ? dim->pwm_freq_hz : DIM_PWM_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "pwm timer");
    ledc_channel_config_t ch = {
        .gpio_num = dim->pin,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = DIM_CHANNEL,
        .timer_sel = DIM_TIMER,
        .duty = 0, // off
        .flags.output_invert = dim->active_low,
    };
    return ledc_channel_config(&ch);
}

static esp_err_t apply_dimming(bool *redraw)
{
    const board_dim_t *dim = &s.board->dim;
    dim_plan_t plan = dim_plan(dim->mode, s.on, s.level, s.allow_hw);
    if (redraw) {
        *redraw = plan.pixels != s.lut.level;
    }
    if (plan.pixels != s.lut.level) {
        dim_lut_build(&s.lut, plan.pixels);
    }
    if (dim->mode == BOARD_DIM_I2C_EXPANDER) {
        return cs_set_brightness(plan.pin);
    }
    if (dim->pin == BOARD_PIN_NONE) {
        return ESP_OK;
    }
    ESP_RETURN_ON_ERROR(
        ledc_set_duty(LEDC_LOW_SPEED_MODE, DIM_CHANNEL, dim_duty(plan.pin, DIM_PWM_BITS)), TAG,
        "duty");
    ESP_RETURN_ON_ERROR(ledc_update_duty(LEDC_LOW_SPEED_MODE, DIM_CHANNEL), TAG, "duty");
    if (dim->mode != BOARD_DIM_SWITCH) {
        return ESP_OK; // only the panel backlight, or proven to wake up without a new start (v1)
    }
    if (plan.pin == 0) {
        s.lost = true; // the pin cuts the supply of the panel controllers on most of these boards
        return ESP_OK;
    }
    if (!s.lost) {
        return ESP_OK;
    }
    s.lost = false;
    if (redraw) {
        *redraw = true;
    }
    vTaskDelay(pdMS_TO_TICKS(10)); // supply
    return panels_start();
}

esp_err_t display_set_brightness(uint8_t level, bool allow_hw, bool *redraw)
{
    if (redraw) {
        *redraw = false;
    }
    ESP_RETURN_ON_FALSE(s.board, ESP_ERR_INVALID_STATE, TAG, "not initialised");
    if (s.bright_set && level == s.level && allow_hw == s.allow_hw) {
        return ESP_OK;
    }
    if (s.bright_set && allow_hw != s.allow_hw && s.board->dim.mode == BOARD_DIM_SWITCH) {
        s.lost = true; // PWM tried out or given up: the controllers may have lost their state
    }
    s.bright_set = true;
    s.level = level;
    s.allow_hw = allow_hw;
    return apply_dimming(redraw);
}

esp_err_t display_power(bool on)
{
    ESP_RETURN_ON_FALSE(s.board, ESP_ERR_INVALID_STATE, TAG, "not initialised");
    if (on == s.on) {
        return ESP_OK;
    }
    if (!on) { // black pixels: some boards cannot switch the panels off, and no old image later
        esp_err_t err = display_fill(DISPLAY_ALL_DIGITS, 0, 0, s.board->panel.width,
                                     s.board->panel.height, 0x0000);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "blank: %s", esp_err_to_name(err));
        }
    }
    s.on = on;
    return s.bright_set ? apply_dimming(NULL) : ESP_OK;
}

esp_err_t display_init(const board_profile_t *board)
{
    ESP_RETURN_ON_FALSE(board, ESP_ERR_INVALID_ARG, TAG, "no board");
    ESP_RETURN_ON_FALSE(!s.board, ESP_ERR_INVALID_STATE, TAG, "already initialised");
    ESP_RETURN_ON_ERROR(board_validate(board, NULL, 0), TAG, "invalid profile");
    s.board = board;
    s.done = xSemaphoreCreateBinary();
    ESP_RETURN_ON_FALSE(s.done, ESP_ERR_NO_MEM, TAG, "semaphore");

    ESP_RETURN_ON_ERROR(cs_init(board), TAG, "chip select");

    uint64_t out_mask = 1ULL << board->spi.dc;
    if (board->spi.rst != BOARD_PIN_NONE) {
        out_mask |= 1ULL << board->spi.rst;
    }
    gpio_config_t io = {.pin_bit_mask = out_mask, .mode = GPIO_MODE_OUTPUT};
    ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "gpio");
    // dark until the panels are initialised and the first brightness is set
    s.on = true;
    dim_lut_build(&s.lut, 255);
    ESP_RETURN_ON_ERROR(dim_pin_init(&board->dim), TAG, "dimming");

    const size_t frame_bytes = (size_t)board->panel.width * board->panel.height * 2;
    spi_bus_config_t bus = {
        .mosi_io_num = board->spi.mosi,
        .miso_io_num = -1,
        .sclk_io_num = board->spi.sclk,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = (int)frame_bytes,
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI_HOST_ID, &bus, SPI_DMA_CH_AUTO), TAG, "spi bus");

    esp_lcd_panel_io_spi_config_t io_cfg = {
        .cs_gpio_num = -1, // chip select is handled by the CS backend
        .dc_gpio_num = board->spi.dc,
        .spi_mode = board->panel.spi_mode,
        .pclk_hz = board->spi.freq_hz,
        .trans_queue_depth = 4,
        .on_color_trans_done = on_color_done,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
    };
    ESP_RETURN_ON_ERROR(
        esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI_HOST_ID, &io_cfg, &s.io), TAG,
        "panel io");
    s.pio = (panel_io_t){.tx_cmd = io_tx_cmd, .delay_ms = io_delay, .ctx = NULL};

    // The SPI driver applies the clock idle level of mode 3 only with the first transaction. With
    // our manual CS already active the panels would see that level change as an extra clock edge
    // and shift every following bit. So send a NOP with no panel selected first (v1 does the
    // same: "Put SPI bus in known state").
    ESP_RETURN_ON_ERROR(io_tx_cmd(NULL, PANEL_CMD_NOP, NULL, 0), TAG, "bus idle level");

    ESP_RETURN_ON_ERROR(panels_start(), TAG, "panels");
    ESP_LOGI(TAG, "%u panels %ux%u ready (SPI %lu MHz, mode %u)", BOARD_NUM_DIGITS,
             board->panel.width, board->panel.height, (unsigned long)(board->spi.freq_hz / 1000000),
             board->panel.spi_mode);
    return ESP_OK;
}

uint16_t display_width(void)
{
    return s.board ? s.board->panel.width : 0;
}

uint16_t display_height(void)
{
    return s.board ? s.board->panel.height : 0;
}

esp_err_t display_area_begin(uint8_t digits, uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    ESP_RETURN_ON_FALSE(s.board && !s.area_open, ESP_ERR_INVALID_STATE, TAG, "state");
    ESP_RETURN_ON_FALSE(digits && !(digits & ~DISPLAY_ALL_DIGITS), ESP_ERR_INVALID_ARG, TAG,
                        "digits");
    ESP_RETURN_ON_ERROR(cs_select(digits), TAG, "select");
    esp_err_t err = panel_set_window(&s.pio, &s.board->panel, x, y, w, h);
    if (err != ESP_OK) {
        cs_select(NO_DIGITS);
        return err;
    }
    dim_area_begin(&s.area, x, y, w);
    s.area_open = true;
    s.first_write = true;
    return ESP_OK;
}

/** Write pixels that already have their final colours. */
static esp_err_t area_write_raw(const uint8_t *data, size_t len)
{
    ESP_RETURN_ON_FALSE(s.area_open, ESP_ERR_INVALID_STATE, TAG, "no area");
    ESP_RETURN_ON_FALSE(data && len && !(len & 1), ESP_ERR_INVALID_ARG, TAG, "data");
    int cmd = s.first_write ? PANEL_CMD_RAMWR : -1; // later chunks continue the RAM write
    s.first_write = false;
    return tx_pixels(cmd, data, len);
}

esp_err_t display_area_write_async(uint8_t *data, size_t len)
{
    ESP_RETURN_ON_FALSE(data, ESP_ERR_INVALID_ARG, TAG, "data");
    if (s.lut.level != 255) {
        dim_pixels(&s.lut, &s.area, data, len);
    }
    return area_write_raw(data, len);
}

esp_err_t display_area_write(uint8_t *data, size_t len)
{
    esp_err_t err = display_area_write_async(data, len);
    return err == ESP_OK ? wait_pixels() : err;
}

esp_err_t display_area_end(void)
{
    ESP_RETURN_ON_FALSE(s.area_open, ESP_ERR_INVALID_STATE, TAG, "no area");
    esp_err_t err = wait_pixels();
    s.area_open = false;
    esp_err_t desel = cs_select(NO_DIGITS);
    return err == ESP_OK ? desel : err;
}

esp_err_t display_fill(uint8_t digits, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                       uint16_t color)
{
    ESP_RETURN_ON_FALSE(s.board, ESP_ERR_INVALID_STATE, TAG, "not initialised");
    size_t rows = h < FILL_ROWS ? h : FILL_ROWS;
    size_t chunk = (size_t)w * rows * 2;
    uint8_t *buf = heap_caps_malloc(chunk, MALLOC_CAP_DMA);
    ESP_RETURN_ON_FALSE(buf, ESP_ERR_NO_MEM, TAG, "fill buffer");
    for (size_t i = 0; i < chunk; i += 2) {
        buf[i] = color >> 8;
        buf[i + 1] = color & 0xFF;
    }
    if (s.lut.level != 255) { // once for all chunks: the pattern repeats every 4 rows
        dim_area_t area;
        dim_area_begin(&area, x, y, w);
        dim_pixels(&s.lut, &area, buf, chunk);
    }
    esp_err_t err = display_area_begin(digits, x, y, w, h);
    for (uint16_t done = 0; err == ESP_OK && done < h; done += rows) {
        size_t n = (h - done < rows ? h - done : rows) * (size_t)w * 2;
        err = area_write_raw(buf, n);
    }
    if (s.area_open) {
        esp_err_t end = display_area_end();
        err = err == ESP_OK ? end : err;
    }
    heap_caps_free(buf);
    return err;
}
