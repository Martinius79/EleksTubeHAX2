# SPDX-License-Identifier: GPL-3.0-or-later
idf_component_register(SRCS "faceview.c"
                       INCLUDE_DIRS "include"
                       REQUIRES board
                       PRIV_REQUIRES clock display esp_timer etf faces freertos heap log)
