// SPDX-License-Identifier: GPL-3.0-or-later
// Safe mode crash counter, see safemode.h.

#include <stddef.h>

#include "safemode.h"

#define MAGIC 0x5AFE0001u

static uint32_t check_word(const safemode_rtc_t *rtc)
{
    return ~(rtc->magic ^ (rtc->crashes << 8) ^ (rtc->forced << 24) ^ 0x3C5A96E1u);
}

static void seal(safemode_rtc_t *rtc)
{
    rtc->magic = MAGIC;
    rtc->check = check_word(rtc);
}

static bool valid(const safemode_rtc_t *rtc)
{
    return rtc->magic == MAGIC && rtc->check == check_word(rtc) && rtc->forced <= 1 &&
           rtc->crashes < 1000;
}

bool safemode_boot(safemode_rtc_t *rtc, safemode_reset_t reset, uint32_t *crashes)
{
    if (!valid(rtc)) {
        rtc->crashes = 0;
        rtc->forced = 0;
    }
    rtc->crashes = reset == SAFEMODE_RESET_CRASH ? rtc->crashes + 1 : 0;
    bool active = rtc->forced || rtc->crashes >= SAFEMODE_CRASHES;
    if (crashes) {
        *crashes = rtc->crashes;
    }
    if (active) {
        rtc->crashes = 0;
    }
    rtc->forced = 0;
    seal(rtc);
    return active;
}

void safemode_stable(safemode_rtc_t *rtc)
{
    rtc->crashes = 0;
    rtc->forced = 0;
    seal(rtc);
}

void safemode_force(safemode_rtc_t *rtc)
{
    if (!valid(rtc)) {
        rtc->crashes = 0;
    }
    rtc->forced = 1;
    seal(rtc);
}
