# SPDX-License-Identifier: GPL-3.0-or-later
# Shared I2C master buses (chips only).
idf_component_register(SRCS "i2cbus.c"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_driver_i2c
                       PRIV_REQUIRES freertos log)
