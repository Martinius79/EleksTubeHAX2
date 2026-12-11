# SPDX-License-Identifier: GPL-3.0-or-later
# gesture.c and sensors.c are pure logic (host-tested); input.c polls buttons, touch pads and the
# gesture sensor on the chips.
if(IDF_TARGET STREQUAL "linux")
    idf_component_register(SRCS "gesture.c" "sensors.c" INCLUDE_DIRS "include" REQUIRES board)
else()
    idf_component_register(SRCS "gesture.c" "sensors.c" "input.c"
                           INCLUDE_DIRS "include"
                           REQUIRES board
                           PRIV_REQUIRES esp_driver_gpio esp_driver_touch_sens esp_timer freertos i2cbus log)
endif()
