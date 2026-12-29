// SPDX-License-Identifier: GPL-3.0-or-later
// Host test runner: runs all test groups and exits with the number of failures.

#include <stdlib.h>

#include "test_groups.h"
#include "unity.h"

void setUp(void) {}

void tearDown(void) {}

void app_main(void)
{
    UNITY_BEGIN();
    run_smoke_tests();
    run_etf_tests();
    run_faces_tests();
    run_face_ink_tests();
    run_face_dot_tests();
    run_board_tests();
    run_panel_tests();
    run_dim_tests();
    run_config_tests();
    run_time_tests();
    run_input_tests();
    run_clock_tests();
    run_rtc_tests();
    run_backlight_tests();
    run_cli_tests();
    run_text_tests();
    run_menu_tests();
    run_net_tests();
    run_api_tests();
    run_ota_tests();
    run_safemode_tests();
    run_logbuf_tests();
    run_update_tests();
    run_mqtt_ha_tests();
    exit(UNITY_END());
}
