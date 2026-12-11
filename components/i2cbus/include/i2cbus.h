// SPDX-License-Identifier: GPL-3.0-or-later
// Shared I2C master buses: the IO expander, RTC chips and the gesture sensor of a board may sit
// on the same pins, so a bus is created once per pin pair and handed to every user.

#pragma once

#include <stdint.h>

#include "driver/i2c_master.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** The bus on (sda, scl), created with internal pull-ups on first use. */
esp_err_t i2cbus_get(int sda, int scl, i2c_master_bus_handle_t *bus);

/** Add a device (7-bit address, `hz` SCL clock) to the bus on (sda, scl). */
esp_err_t i2cbus_add_device(int sda, int scl, uint8_t addr, uint32_t hz,
                            i2c_master_dev_handle_t *dev);

/** Write `reg` followed by `len` bytes. */
esp_err_t i2cbus_write_reg(i2c_master_dev_handle_t dev, uint8_t reg, const uint8_t *data,
                           size_t len);

/** Read `len` bytes starting at `reg`. */
esp_err_t i2cbus_read_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif
