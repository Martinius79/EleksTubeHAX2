// SPDX-License-Identifier: GPL-3.0-or-later
// Shared I2C master buses, see i2cbus.h.

#include "i2cbus.h"

#include <string.h>

#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "i2cbus";

#define MAX_BUSES  2 // NovelLife SE: gesture sensor and RTC on separate buses
#define TIMEOUT_MS 50

static struct {
    int sda, scl;
    i2c_master_bus_handle_t handle;
} s_buses[MAX_BUSES];
static size_t s_count;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;

esp_err_t i2cbus_get(int sda, int scl, i2c_master_bus_handle_t *bus)
{
    ESP_RETURN_ON_FALSE(bus && sda >= 0 && scl >= 0, ESP_ERR_INVALID_ARG, TAG, "args");
    taskENTER_CRITICAL(&s_lock);
    for (size_t i = 0; i < s_count; i++) {
        if (s_buses[i].sda == sda && s_buses[i].scl == scl) {
            *bus = s_buses[i].handle;
            taskEXIT_CRITICAL(&s_lock);
            return ESP_OK;
        }
    }
    taskEXIT_CRITICAL(&s_lock);
    ESP_RETURN_ON_FALSE(s_count < MAX_BUSES, ESP_ERR_NO_MEM, TAG, "too many buses");
    i2c_master_bus_config_t cfg = {
        .i2c_port = -1, // any free controller
        .sda_io_num = sda,
        .scl_io_num = scl,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t h;
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&cfg, &h), TAG, "bus on SDA %d / SCL %d", sda, scl);
    taskENTER_CRITICAL(&s_lock);
    s_buses[s_count].sda = sda;
    s_buses[s_count].scl = scl;
    s_buses[s_count].handle = h;
    s_count++;
    taskEXIT_CRITICAL(&s_lock);
    *bus = h;
    return ESP_OK;
}

esp_err_t i2cbus_add_device(int sda, int scl, uint8_t addr, uint32_t hz,
                            i2c_master_dev_handle_t *dev)
{
    i2c_master_bus_handle_t bus;
    ESP_RETURN_ON_ERROR(i2cbus_get(sda, scl, &bus), TAG, "bus");
    ESP_RETURN_ON_ERROR(i2c_master_probe(bus, addr, TIMEOUT_MS), TAG, "no device at 0x%02x", addr);
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = hz,
    };
    return i2c_master_bus_add_device(bus, &cfg, dev);
}

esp_err_t i2cbus_write_reg(i2c_master_dev_handle_t dev, uint8_t reg, const uint8_t *data,
                           size_t len)
{
    uint8_t buf[16];
    ESP_RETURN_ON_FALSE(len < sizeof(buf), ESP_ERR_INVALID_SIZE, TAG, "too long");
    buf[0] = reg;
    if (len) {
        memcpy(buf + 1, data, len);
    }
    return i2c_master_transmit(dev, buf, len + 1, TIMEOUT_MS);
}

esp_err_t i2cbus_read_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *data, size_t len)
{
    return i2c_master_transmit_receive(dev, &reg, 1, data, len, TIMEOUT_MS);
}
