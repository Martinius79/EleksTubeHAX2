# SPDX-License-Identifier: GPL-3.0-or-later
# face_ink.c and face_dot.c are pure (host-tested); faceview.c draws on the panels.
if(IDF_TARGET STREQUAL "linux")
    idf_component_register(SRCS "face_ink.c" "face_dot.c" INCLUDE_DIRS "include" REQUIRES board)
else()
    idf_component_register(SRCS "faceview.c" "face_ink.c" "face_dot.c"
                           INCLUDE_DIRS "include"
                           REQUIRES board
                           PRIV_REQUIRES clock display esp_timer etf faces freertos heap log text)
endif()
