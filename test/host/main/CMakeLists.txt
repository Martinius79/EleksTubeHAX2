# SPDX-License-Identifier: GPL-3.0-or-later
# Add a test_<component>.c per component under test and list the component in REQUIRES.
idf_component_register(SRCS "test_main.c" "test_smoke.c" "test_etf.c" "test_faces.c" "test_face_ink.c" "test_face_dot.c" "test_board.c" "test_panel.c" "test_dim.c" "test_config.c" "test_time.c" "test_input.c" "test_clock.c" "test_rtc.c" "test_backlight.c" "test_cli.c" "test_text.c" "test_menu.c" "test_net.c" "test_api.c" "test_ota.c" "test_safemode.c" "test_update.c" "test_mqtt_ha.c" "test_logbuf.c"
                       INCLUDE_DIRS "."
                       REQUIRES unity etf faces faceview board display config timekeeping input clock hwclock backlight cli text menu net api ota safemode update mqtt_ha logbuf espressif__cjson)
