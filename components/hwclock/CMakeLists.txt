# SPDX-License-Identifier: GPL-3.0-or-later
# ds1302.c and hwclock_time.c are pure logic (host-tested); rtc.c binds them to GPIOs.
if(IDF_TARGET STREQUAL "linux")
    idf_component_register(SRCS "ds1302.c" "hwclock_time.c"
                           INCLUDE_DIRS "include" "."
                           REQUIRES board)
else()
    idf_component_register(SRCS "ds1302.c" "hwclock_time.c" "hwclock.c"
                           INCLUDE_DIRS "include"
                           PRIV_INCLUDE_DIRS "."
                           REQUIRES board
                           PRIV_REQUIRES esp_driver_gpio esp_rom log timekeeping)
endif()
