# SPDX-License-Identifier: GPL-3.0-or-later
# logbuf_core.c is pure (host-tested); logbuf.c hooks the ESP-IDF log and sends it to syslog.
if(IDF_TARGET STREQUAL "linux")
    idf_component_register(SRCS "logbuf_core.c" INCLUDE_DIRS "include")
else()
    idf_component_register(SRCS "logbuf_core.c" "logbuf.c"
                           INCLUDE_DIRS "include"
                           PRIV_REQUIRES config esp_app_format esp_system freertos log lwip net)
endif()
