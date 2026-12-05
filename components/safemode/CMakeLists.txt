# SPDX-License-Identifier: GPL-3.0-or-later
# safemode_logic.c is pure (host-tested); safemode.c keeps the counter in RTC memory on the chips.
if(IDF_TARGET STREQUAL "linux")
    idf_component_register(SRCS "safemode_logic.c" INCLUDE_DIRS "include")
else()
    idf_component_register(SRCS "safemode_logic.c" "safemode.c"
                           INCLUDE_DIRS "include"
                           PRIV_REQUIRES esp_system esp_timer log)
endif()
