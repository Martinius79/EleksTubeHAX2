# SPDX-License-Identifier: GPL-3.0-or-later
# api_config.c is pure (host-tested); api_http.c runs the HTTP server on the chips.
if(IDF_TARGET STREQUAL "linux")
    idf_component_register(SRCS "api_config.c"
                           INCLUDE_DIRS "include"
                           PRIV_REQUIRES config timekeeping)
else()
    idf_component_register(SRCS "api_config.c" "api_http.c"
                           INCLUDE_DIRS "include"
                           PRIV_REQUIRES backlight board config display esp_app_format esp_http_server espcoredump esp_partition esp_timer
                                         factory faces faceview heap logbuf mdns net ota safemode storage timekeeping update webui)
endif()
