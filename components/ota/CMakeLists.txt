# SPDX-License-Identifier: GPL-3.0-or-later
# ota_image.c is pure (host-tested); ota.c writes the other app slot on the chips.
if(IDF_TARGET STREQUAL "linux")
    idf_component_register(SRCS "ota_image.c" INCLUDE_DIRS "include")
else()
    idf_component_register(SRCS "ota_image.c" "ota.c"
                           INCLUDE_DIRS "include"
                           PRIV_REQUIRES app_update esp_app_format esp_partition esp_system esp_timer)
endif()
