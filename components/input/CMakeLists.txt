# SPDX-License-Identifier: GPL-3.0-or-later
# gesture.c is pure logic (host-tested); input.c polls the GPIOs on the chips.
if(IDF_TARGET STREQUAL "linux")
    idf_component_register(SRCS "gesture.c" INCLUDE_DIRS "include" REQUIRES board)
else()
    idf_component_register(SRCS "gesture.c" "input.c"
                           INCLUDE_DIRS "include"
                           REQUIRES board
                           PRIV_REQUIRES esp_driver_gpio esp_timer freertos log)
endif()
