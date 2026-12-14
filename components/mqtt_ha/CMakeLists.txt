# SPDX-License-Identifier: GPL-3.0-or-later
# mqtt_ha_logic.c is pure (host-tested); mqtt_ha.c runs the MQTT client on the chips.
if(IDF_TARGET STREQUAL "linux")
    idf_component_register(SRCS "mqtt_ha_logic.c"
                           INCLUDE_DIRS "include"
                           PRIV_REQUIRES backlight config espressif__cjson)
    target_link_libraries(${COMPONENT_LIB} PRIVATE m)  # round() from libm on the host
else()
    idf_component_register(SRCS "mqtt_ha_logic.c" "mqtt_ha.c"
                           INCLUDE_DIRS "include"
                           PRIV_REQUIRES api backlight board config esp_app_format esp_timer espressif__cjson
                                         espressif__mqtt mbedtls net nvs_flash storage update)
endif()
