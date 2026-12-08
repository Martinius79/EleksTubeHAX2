# SPDX-License-Identifier: GPL-3.0-or-later
idf_component_register(SRCS "factory.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES config faceview log storage)
