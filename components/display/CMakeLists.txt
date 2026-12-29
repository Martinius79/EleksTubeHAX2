# SPDX-License-Identifier: GPL-3.0-or-later
# panel.c, dim.c and cs_bits.c are pure logic (host-tested); the transport needs the chip's SPI,
# GPIO and I2C drivers.
if(IDF_TARGET STREQUAL "linux")
    idf_component_register(SRCS "panel.c" "dim.c" "cs_bits.c"
                           INCLUDE_DIRS "include" "."
                           REQUIRES board)
    target_link_libraries(${COMPONENT_LIB} PRIVATE m)  # powf from libm on the host
else()
    idf_component_register(SRCS "panel.c" "dim.c" "cs_bits.c" "display.c" "cs.c"
                           INCLUDE_DIRS "include"
                           PRIV_INCLUDE_DIRS "."
                           REQUIRES board
                           PRIV_REQUIRES esp_lcd esp_driver_spi esp_driver_gpio esp_driver_ledc freertos i2cbus log)
endif()
