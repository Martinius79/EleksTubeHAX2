# SPDX-License-Identifier: GPL-3.0-or-later
idf_component_register(SRCS "main.c" "ui.c"
                       INCLUDE_DIRS "."
                       REQUIRES api backlight board cli clock config display esp_driver_gpio etf faces factory faceview hwclock input logbuf menu mqtt_ha net ota safemode storage text timekeeping update watchdog esp_timer esp_app_format espcoredump heap nvs_flash freertos)
