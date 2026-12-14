# SPDX-License-Identifier: GPL-3.0-or-later
# effects.c and colors.c are pure logic (host-tested); backlight.c drives WS2812 LEDs via espressif/led_strip.
if(IDF_TARGET STREQUAL "linux")
    idf_component_register(SRCS "effects.c" "colors.c" INCLUDE_DIRS "include" REQUIRES board)
    target_link_libraries(${COMPONENT_LIB} PRIVATE m)  # exp/sin/cos from libm on the host
else()
    idf_component_register(SRCS "effects.c" "colors.c" "backlight.c"
                           INCLUDE_DIRS "include"
                           REQUIRES board
                           PRIV_REQUIRES config esp_driver_spi esp_hal_rmt esp_timer freertos log)
endif()
