// SPDX-License-Identifier: GPL-3.0-or-later
// RTC watchdog, see watchdog.h.

#include "watchdog.h"

#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal/wdt_hal.h"
#include "soc/rtc.h"
#include "soc/timer_group_struct.h"

static const char *TAG = "watchdog";

static wdt_hal_context_t s_rwdt = RWDT_HAL_CONTEXT_DEFAULT();

static void feed(void *arg)
{
    wdt_hal_write_protect_disable(&s_rwdt);
    wdt_hal_feed(&s_rwdt);
    wdt_hal_write_protect_enable(&s_rwdt);
}

esp_err_t watchdog_start(void)
{
    static esp_timer_handle_t timer;
    ESP_RETURN_ON_FALSE(!timer, ESP_ERR_INVALID_STATE, TAG, "already started");
    const esp_timer_create_args_t args = {
        .callback = feed, .name = "watchdog", .skip_unhandled_events = true};
    ESP_RETURN_ON_ERROR(esp_timer_create(&args, &timer), TAG, "timer");
    // feeding first: a watchdog nobody feeds would restart a healthy clock
    ESP_RETURN_ON_ERROR(esp_timer_start_periodic(timer, WATCHDOG_FEED_MS * 1000ULL), TAG, "timer");

    uint32_t ticks = (uint32_t)((uint64_t)WATCHDOG_TIMEOUT_MS * rtc_clk_slow_freq_get_hz() / 1000);
    wdt_hal_init(&s_rwdt, WDT_RWDT, 0, false);
    wdt_hal_write_protect_disable(&s_rwdt);
    // Not RESET_RTC: a system reset leaves the RTC domain alone, where the log and the crash
    // counter are kept
    wdt_hal_config_stage(&s_rwdt, WDT_STAGE0, ticks, WDT_STAGE_ACTION_RESET_SYSTEM);
    wdt_hal_enable(&s_rwdt);
    wdt_hal_write_protect_enable(&s_rwdt);
    ESP_LOGI(TAG, "restart after a hang of %d s", WATCHDOG_TIMEOUT_MS / 1000);
    return ESP_OK;
}

static void stop_watchdog(wdt_inst_t inst, timg_dev_t *dev)
{
    wdt_hal_context_t wdt = {.inst = inst, .mwdt_dev = dev};
    wdt_hal_write_protect_disable(&wdt);
    wdt_hal_disable(&wdt);
    wdt_hal_write_protect_enable(&wdt);
}

static void hang_task(void *arg)
{
    portDISABLE_INTERRUPTS();
    for (;;) {
    }
}

void watchdog_test_hang(void)
{
    ESP_LOGW(TAG, "test: hanging, restart in %d s at most", WATCHDOG_TIMEOUT_MS / 1000);
    vTaskDelay(pdMS_TO_TICKS(1000));    // let the log line out
    stop_watchdog(WDT_MWDT0, &TIMERG0); // task watchdog
    stop_watchdog(WDT_MWDT1, &TIMERG1); // interrupt watchdog
    // the other core first: this one does not come back
    BaseType_t self = xPortGetCoreID();
    for (BaseType_t core = 0; core < portNUM_PROCESSORS; core++) {
        if (core != self) {
            xTaskCreatePinnedToCore(hang_task, "hang", 2048, NULL, configMAX_PRIORITIES - 1, NULL,
                                    core);
        }
    }
    hang_task(NULL);
}
