// SPDX-License-Identifier: GPL-3.0-or-later
// Panel command layer (see panel.h).

#include "panel.h"

typedef struct {
    uint8_t cmd;
    uint8_t len;
    uint8_t data[16];
    uint8_t delay_ms;
} panel_cmd_t;

// ST7789 init from EleksTubeHAX v1 (modified TFT_eSPI, ST7789_Init.h). The panels are reset via
// the RST line before this; TFT_eSPI only sends SWRESET when there is no RST line. MADCTL and
// INVON/INVOFF are inserted from the board profile.
static const panel_cmd_t ST7789_INIT[] = {
    {PANEL_CMD_SLPOUT, 0, {0}, 120},
    {PANEL_CMD_NORON, 0, {0}, 0},
    {0xB6, 2, {0x0A, 0x82}, 0},        // display function control
    {0xB0, 2, {0x00, 0xE0}, 0},        // RAMCTRL: big-endian pixels, 5->6 bit: r0 = r5, b0 = b5
    {PANEL_CMD_COLMOD, 1, {0x55}, 10}, // 16 bit/pixel
    {0xB2, 5, {0x0C, 0x0C, 0x00, 0x33, 0x33}, 0}, // porch control
    {0xB7, 1, {0x35}, 0},                         // gate control VGH/VGL
    {0xBB, 1, {0x28}, 0},                         // VCOM
    {0xC0, 1, {0x0C}, 0},                         // LCM control
    {0xC2, 2, {0x01, 0xFF}, 0},                   // VDV/VRH enable
    {0xC3, 1, {0x10}, 0},                         // VRH
    {0xC4, 1, {0x20}, 0},                         // VDV
    {0xC6, 1, {0x0F}, 0},                         // frame rate 60 Hz
    {0xD0, 2, {0xA4, 0xA1}, 0},                   // power control 1
    {0xE0,
     14,
     {0xD0, 0x00, 0x02, 0x07, 0x0A, 0x28, 0x32, 0x44, 0x42, 0x06, 0x0E, 0x12, 0x14, 0x17},
     0}, // positive gamma
    {0xE1,
     14,
     {0xD0, 0x00, 0x02, 0x07, 0x0A, 0x28, 0x31, 0x54, 0x47, 0x0E, 0x1C, 0x17, 0x1B, 0x1E},
     0}, // negative gamma
};

// ST7735R init from EleksTubeHAX v1 (modified TFT_eSPI, ST7735_Init.h: Rcmd1 + Rcmd3; the
// address window of Rcmd2 is set for every draw anyway). Used by the 80x160 panels of the DEsign
// (red tab) and the MarvelTubes Mini (green tab, inverted). MADCTL and INVON/INVOFF are inserted
// from the board profile.
static const panel_cmd_t ST7735_INIT[] = {
    {PANEL_CMD_SWRESET, 0, {0}, 150},
    {PANEL_CMD_SLPOUT, 0, {0}, 250},
    {0xB1, 3, {0x01, 0x2C, 0x2D}, 0},                   // FRMCTR1: frame rate, normal mode
    {0xB2, 3, {0x01, 0x2C, 0x2D}, 0},                   // FRMCTR2: idle mode
    {0xB3, 6, {0x01, 0x2C, 0x2D, 0x01, 0x2C, 0x2D}, 0}, // FRMCTR3: partial mode
    {0xB4, 1, {0x07}, 0},                               // INVCTR: no inversion
    {0xC0, 3, {0xA2, 0x02, 0x84}, 0},                   // PWCTR1: -4.6 V, auto mode
    {0xC1, 1, {0xC5}, 0},                               // PWCTR2: VGH25 2.4 V, VGSEL -10 V
    {0xC2, 2, {0x0A, 0x00}, 0},                         // PWCTR3: opamp current small
    {0xC3, 2, {0x8A, 0x2A}, 0},                         // PWCTR4: BCLK/2
    {0xC4, 2, {0x8A, 0xEE}, 0},                         // PWCTR5
    {0xC5, 1, {0x0E}, 0},                               // VMCTR1
    {PANEL_CMD_COLMOD, 1, {0x05}, 0},                   // 16 bit/pixel
    {0xE0,
     16,
     {0x02, 0x1C, 0x07, 0x12, 0x37, 0x32, 0x29, 0x2D, 0x29, 0x25, 0x2B, 0x39, 0x00, 0x01, 0x03,
      0x10},
     0}, // positive gamma
    {0xE1,
     16,
     {0x03, 0x1D, 0x07, 0x06, 0x2E, 0x2C, 0x29, 0x2D, 0x2E, 0x2E, 0x37, 0x3F, 0x00, 0x00, 0x02,
      0x10},
     0}, // negative gamma
    {PANEL_CMD_NORON, 0, {0}, 10},
};

static esp_err_t send(const panel_io_t *io, uint8_t cmd, const uint8_t *data, size_t len,
                      uint32_t delay)
{
    esp_err_t err = io->tx_cmd(io->ctx, cmd, data, len);
    if (err == ESP_OK && delay) {
        io->delay_ms(io->ctx, delay);
    }
    return err;
}

esp_err_t panel_init_sequence(const panel_io_t *io, const board_panel_t *panel)
{
    if (!io || !panel) {
        return ESP_ERR_INVALID_ARG;
    }
    const panel_cmd_t *seq;
    size_t count;
    uint8_t madctl = panel->bgr ? PANEL_MADCTL_BGR : 0x00;
    switch (panel->type) {
        case BOARD_PANEL_ST7789:
            seq = ST7789_INIT;
            count = sizeof(ST7789_INIT) / sizeof(ST7789_INIT[0]);
            break; // portrait, no mirroring
        case BOARD_PANEL_ST7735:
            seq = ST7735_INIT;
            count = sizeof(ST7735_INIT) / sizeof(ST7735_INIT[0]);
            // portrait as TFT_eSPI's rotation 0 of the 160x80 tabs: mirrored X and Y, and the
            // horizontal refresh order with it
            madctl |= PANEL_MADCTL_MX | PANEL_MADCTL_MY | PANEL_MADCTL_MH;
            break;
        default:
            return ESP_ERR_NOT_SUPPORTED;
    }
    esp_err_t err = ESP_OK;
    for (size_t i = 0; err == ESP_OK && i < count; i++) {
        const panel_cmd_t *c = &seq[i];
        err = send(io, c->cmd, c->data, c->len, c->delay_ms);
        if (err == ESP_OK && c->cmd == PANEL_CMD_NORON) {
            err = send(io, PANEL_CMD_MADCTL, &madctl, 1, 0);
        }
    }
    if (err == ESP_OK) {
        err = send(io, panel->invert ? PANEL_CMD_INVON : PANEL_CMD_INVOFF, NULL, 0, 120);
    }
    if (err == ESP_OK) {
        err = send(io, PANEL_CMD_DISPON, NULL, 0, 120);
    }
    return err;
}

esp_err_t panel_set_window(const panel_io_t *io, const board_panel_t *panel, uint16_t x, uint16_t y,
                           uint16_t w, uint16_t h)
{
    if (!io || !panel || w == 0 || h == 0 || (uint32_t)x + w > panel->width ||
        (uint32_t)y + h > panel->height) {
        return ESP_ERR_INVALID_ARG;
    }
    uint16_t x0 = x + panel->x_offset, x1 = x0 + w - 1;
    uint16_t y0 = y + panel->y_offset, y1 = y0 + h - 1;
    uint8_t col[4] = {x0 >> 8, x0 & 0xFF, x1 >> 8, x1 & 0xFF};
    uint8_t row[4] = {y0 >> 8, y0 & 0xFF, y1 >> 8, y1 & 0xFF};
    esp_err_t err = send(io, PANEL_CMD_CASET, col, sizeof(col), 0);
    return err == ESP_OK ? send(io, PANEL_CMD_RASET, row, sizeof(row), 0) : err;
}
