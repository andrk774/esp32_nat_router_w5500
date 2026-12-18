#include "rules.h"
#include <string.h>

static bool field_valid(const char *value, size_t capacity, size_t min, bool ascii)
{
    for (size_t i = 0; i < capacity; ++i) {
        unsigned char c = value[i];
        if (!c) {
            return i >= min;
        }
        if (c < 32 || c == 127 || (ascii && c > 126)) {
            return false;
        }
    }
    return false;
}

bool profile_valid(const router_profile_t *p, bool wifi_wan)
{
    if (!p || !field_valid(p->ap_ssid, sizeof(p->ap_ssid), 1, false) ||
        !field_valid(p->ap_key, sizeof(p->ap_key), 12, true)) {
        return false;
    }
    if (!wifi_wan) {
        return !p->wan_ssid[0] && !p->wan_key[0];
    }
    return field_valid(p->wan_ssid, sizeof(p->wan_ssid), 1, false) &&
           field_valid(p->wan_key, sizeof(p->wan_key), 8, true) &&
           strcmp(p->wan_ssid, p->ap_ssid) != 0 && strcmp(p->wan_key, p->ap_key) != 0;
}

uint32_t lan_gateway(uint32_t wan, uint32_t mask)
{
    // Intersect the two networks using the shorter prefix, including for /25+.
    if (!wan || !mask || (~mask & (~mask + 1u))) {
        return 0;
    }
    uint32_t prefix = mask & 0xffffff00u;
    return ((wan ^ 0xc0a80401u) & prefix) ? 0xc0a80401u : 0x0a2a0001u;
}

unsigned retry_seconds(unsigned previous)
{
    return previous == 0 ? 1 : previous >= 15 ? 30 : previous * 2;
}

static uint32_t address(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

bool ipv4_allowed(const uint8_t *p, unsigned length, uint32_t local, bool lan, bool ready)
{
    // lwIP calls the hook before header length validation and fragment reassembly.
    if (length < 20 || p[0] >> 4 != 4 || (p[6] & 0x3f) || p[7]) {
        return false;
    }
    unsigned header = 4u * (p[0] & 15u);
    unsigned total = 256u * p[2] + p[3];
    unsigned required = header + (p[9] == 6 ? 20u : 8u);
    if (header < 20 || required > length || required > total) {
        return false;
    }
    const uint8_t *payload = p + header;
    bool udp = p[9] == 17;
    uint32_t src = address(p + 12), dst = address(p + 16);
    if (!lan) {
        // Initial DHCP replies can be unicast to an address not yet assigned.
        if (udp && !payload[0] && payload[1] == 67 && !payload[2] && payload[3] == 68) {
            return true;
        }
        // Only accept traffic addressed to the WAN, before reverse translation.
        return ready && local && dst == local;
    }
    if (!ready) {
        return false;
    }
    if (udp && !payload[0] && payload[1] == 68 && !payload[2] && payload[3] == 67 &&
        (dst == UINT32_MAX || dst == local)) {
        return true;
    }
    if (((src ^ local) >> 8) || (src & 255) < 2 || (src & 255) == 255) {
        return false;
    }
    // lwIP NAPT supports TCP, UDP and ICMP echo requests on this path.
    return p[9] == 6 || udp || (p[9] == 1 && payload[0] == 8);
}
