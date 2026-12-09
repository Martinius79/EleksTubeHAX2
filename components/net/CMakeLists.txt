# SPDX-License-Identifier: GPL-3.0-or-later
# net_backoff.c is pure (host-tested); net.c runs WiFi on the chips.
if(IDF_TARGET STREQUAL "linux")
    idf_component_register(SRCS "net_backoff.c" INCLUDE_DIRS "include")
else()
    idf_component_register(SRCS "net_backoff.c" "net.c"
                           INCLUDE_DIRS "include"
                           REQUIRES esp_wifi esp_netif esp_event
                           PRIV_REQUIRES board config esp_timer mdns timekeeping)
endif()
