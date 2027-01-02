# SPDX-License-Identifier: GPL-3.0-or-later
# Hardware only: nothing to build for the host tests.
if(IDF_TARGET STREQUAL "linux")
    idf_component_register(INCLUDE_DIRS "include")
else()
    idf_component_register(SRCS "watchdog.c"
                           INCLUDE_DIRS "include"
                           PRIV_REQUIRES esp_hal_wdt esp_hw_support esp_timer freertos log)
endif()
