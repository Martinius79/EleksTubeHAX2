# SPDX-License-Identifier: GPL-3.0-or-later
# update_logic.c is pure (host-tested); update.c downloads releases on the chips.
if(IDF_TARGET STREQUAL "linux")
    idf_component_register(SRCS "update_logic.c"
                           INCLUDE_DIRS "include"
                           PRIV_REQUIRES espressif__cjson)
else()
    idf_component_register(SRCS "update_logic.c" "update.c"
                           INCLUDE_DIRS "include"
                           PRIV_REQUIRES app_update config esp_http_client esp_timer espressif__cjson
                                         mbedtls net ota)
endif()
