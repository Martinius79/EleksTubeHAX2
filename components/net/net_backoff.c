// SPDX-License-Identifier: GPL-3.0-or-later
// Reconnect delays, state names, setup network rule and captive DNS answers, see net.h
// (pure, host-tested).

#include <string.h>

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

bool net_ap_wanted(net_ap_mode_t mode, bool wifi_on, net_state_t state, uint32_t offline_ms)
{
    switch (mode) {
        case NET_AP_NEVER:
            return false;
        case NET_AP_ALWAYS:
            return true;
        case NET_AP_AUTO:
            break;
    }
    if (!wifi_on || state == NET_CONNECTED) {
        return false;
    }
    return state == NET_NO_CONFIG || offline_ms >= NET_AP_AFTER_MS;
}

#define DNS_HEADER 12

int net_dns_answer(const uint8_t *query, size_t len, const uint8_t ip[4], uint8_t *out,
                   size_t out_size)
{
    if (len < DNS_HEADER || (query[2] & 0x80) || (query[2] & 0x78)) {
        return -1; // too short, a response, or not a standard query
    }
    if (query[4] != 0 || query[5] != 1) {
        return -1; // exactly one question expected
    }
    size_t p = DNS_HEADER;
    while (p < len && query[p] != 0) { // QNAME labels
        if (query[p] & 0xC0) {
            return -1; // no compression in questions
        }
        p += 1 + query[p];
    }
    if (p + 5 > len) {
        return -1;
    }
    size_t qend = p + 5; // zero byte + QTYPE + QCLASS
    bool a_in = query[p + 1] == 0 && query[p + 2] == 1 && query[p + 3] == 0 && query[p + 4] == 1;
    size_t total = qend + (a_in ? 16 : 0);
    if (total > out_size) {
        return -1;
    }
    memcpy(out, query, qend); // header + question; additional records (EDNS) are dropped
    out[2] = 0x80 | 0x04 | (query[2] & 0x01); // response, authoritative, keep RD
    out[3] = 0x80;                            // recursion available, no error
    out[6] = 0;
    out[7] = a_in ? 1 : 0; // ANCOUNT
    memset(out + 8, 0, 4); // NSCOUNT, ARCOUNT
    if (a_in) {
        // name = pointer to the question, type A, class IN, TTL 60 s, 4 bytes of address
        static const uint8_t rr[] = {0xC0, DNS_HEADER, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4};
        memcpy(out + qend, rr, sizeof(rr));
        memcpy(out + qend + sizeof(rr), ip, 4);
    }
    return (int)total;
}
