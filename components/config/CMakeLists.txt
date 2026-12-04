# SPDX-License-Identifier: GPL-3.0-or-later
set(srcs "config.c" "config_items.c" "config_mem.c")
set(priv_requires freertos)
if(NOT IDF_TARGET STREQUAL "linux")
    list(APPEND srcs "config_nvs.c")
    list(APPEND priv_requires nvs_flash esp_timer)
endif()

idf_component_register(SRCS ${srcs}
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES ${priv_requires})
