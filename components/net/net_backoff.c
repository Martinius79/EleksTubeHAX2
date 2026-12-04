// SPDX-License-Identifier: GPL-3.0-or-later
// Reconnect delays and state names, see net.h (pure, host-tested).

#include "net.h"

uint32_t net_backoff_ms(uint32_t attempt)
{
    uint32_t ms = NET_BACKOFF_FIRST_MS;
    for (uint32_t i = 0; i < attempt && ms < NET_BACKOFF_MAX_MS; i++) {
        ms *= 2;
    }
    return ms < NET_BACKOFF_MAX_MS ? ms : NET_BACKOFF_MAX_MS;
}

const char *net_state_name(net_state_t state)
{
    switch (state) {
        case NET_OFF:
            return "off";
        case NET_NO_CONFIG:
            return "not set up";
        case NET_CONNECTING:
            return "connecting";
        case NET_CONNECTED:
            return "connected";
    }
    return "?";
}
