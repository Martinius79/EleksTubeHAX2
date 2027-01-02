# SPDX-License-Identifier: GPL-3.0-or-later
# cli_parse.c is pure (host-tested); cli.c registers the esp_console commands on the chips.
if(IDF_TARGET STREQUAL "linux")
    idf_component_register(SRCS "cli_parse.c" INCLUDE_DIRS "include")
else()
    idf_component_register(SRCS "cli_parse.c" "cli.c"
                           INCLUDE_DIRS "include"
                           PRIV_REQUIRES board config console espcoredump esp_hal_usb esp_system factory faceview freertos heap hwclock mqtt_ha net storage timekeeping update watchdog)
endif()
