// SPDX-License-Identifier: GPL-3.0-or-later
// One run_<group>_tests() per test file; called from test_main.c.

#pragma once

void run_smoke_tests(void);
void run_etf_tests(void);
void run_faces_tests(void);
void run_face_ink_tests(void);
void run_face_dot_tests(void);
void run_board_tests(void);
void run_panel_tests(void);
void run_dim_tests(void);
void run_config_tests(void);
void run_time_tests(void);
void run_input_tests(void);
void run_clock_tests(void);
void run_rtc_tests(void);
void run_backlight_tests(void);
void run_cli_tests(void);
void run_text_tests(void);
void run_menu_tests(void);
void run_net_tests(void);
void run_api_tests(void);
void run_ota_tests(void);
void run_safemode_tests(void);
void run_logbuf_tests(void);
void run_update_tests(void);
void run_mqtt_ha_tests(void);
