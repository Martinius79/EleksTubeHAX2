# SPDX-License-Identifier: GPL-3.0-or-later
# text_font.c is pure (host-tested); text_view.c draws on the panels.
if(IDF_TARGET STREQUAL "linux")
    idf_component_register(SRCS "text_font.c" INCLUDE_DIRS "include")
else()
    idf_component_register(SRCS "text_font.c" "text_view.c"
                           INCLUDE_DIRS "include"
                           PRIV_REQUIRES display heap)
endif()
