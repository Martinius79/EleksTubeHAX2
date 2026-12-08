// SPDX-License-Identifier: GPL-3.0-or-later
// Safe mode on the chips: counter in RTC memory, reset reason, stability timer.

#include "safemode.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"

static const char *TAG = "safemode";

RTC_NOINIT_ATTR static safemode_rtc_t s_rtc;
static bool s_active;
static uint32_t s_crashes;

static safemode_reset_t classify(esp_reset_reason_t r)
{
    switch (r) {
        case ESP_RST_PANIC:
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT:
        case ESP_RST_BROWNOUT:
            return SAFEMODE_RESET_CRASH;
        default:
            return SAFEMODE_RESET_CLEAN;
    }
}

static void on_stable(void *arg)
{
    safemode_stable(&s_rtc);
    ESP_LOGI(TAG, "running stable, crash counter cleared");
}

bool safemode_init(void)
{
    esp_reset_reason_t reason = esp_reset_reason();
    s_active = safemode_boot(&s_rtc, classify(reason), &s_crashes);
    if (s_active) {
        ESP_LOGE(TAG, "SAFE MODE (%s): displays off, only network, web UI and console run",
                 s_crashes ? "repeated crashes" : "requested");
        return true;
    }
    if (s_crashes) {
        ESP_LOGW(TAG, "crash reset %u of %d before safe mode", (unsigned)s_crashes,
                 SAFEMODE_CRASHES);
    }
    static esp_timer_handle_t timer;
    const esp_timer_create_args_t args = {.callback = on_stable, .name = "safemode"};
    if (esp_timer_create(&args, &timer) == ESP_OK) {
        esp_timer_start_once(timer, SAFEMODE_STABLE_MS * 1000ULL);
    }
    return false;
}

bool safemode_active(void)
{
    return s_active;
}

uint32_t safemode_crashes(void)
{
    return s_active ? s_crashes : 0;
}

void safemode_request(void)
{
    safemode_force(&s_rtc);
    ESP_LOGW(TAG, "safe mode requested for the next start");
}
