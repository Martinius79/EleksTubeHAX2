# SPDX-License-Identifier: GPL-3.0-or-later
# Pure logic: builds for the chips and the linux host tests.
idf_component_register(SRCS "menu.c"
                       INCLUDE_DIRS "include"
                       REQUIRES input
                       PRIV_REQUIRES config)
