# SPDX-License-Identifier: GPL-3.0-or-later
idf_component_register(SRCS "main.c" "display_test.c" "clock_mode.c"
                       INCLUDE_DIRS "."
                       REQUIRES backlight board cli clock config display etf faces faceview hwclock input timekeeping esp_timer esp_app_format heap nvs_flash freertos)
