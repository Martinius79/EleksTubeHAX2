# SPDX-License-Identifier: GPL-3.0-or-later
# ds1302.c, rtc_i2c.c and hwclock_time.c are pure logic (host-tested); hwclock.c binds them to
# the GPIOs / I2C bus of the board.
if(IDF_TARGET STREQUAL "linux")
    idf_component_register(SRCS "ds1302.c" "rtc_i2c.c" "hwclock_time.c"
                           INCLUDE_DIRS "include" "."
                           REQUIRES board)
else()
    idf_component_register(SRCS "ds1302.c" "rtc_i2c.c" "hwclock_time.c" "hwclock.c"
                           INCLUDE_DIRS "include"
                           PRIV_INCLUDE_DIRS "."
                           REQUIRES board
                           PRIV_REQUIRES esp_driver_gpio esp_rom i2cbus log timekeeping)
endif()
