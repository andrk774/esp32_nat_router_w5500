#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

typedef enum { WAN_NONE, WAN_ETH, WAN_WIFI, WAN_PPP, WAN_RNDIS, WAN_ECM } wan_mode_t;
static inline const char *wan_name(wan_mode_t m) {
    static const char *const names[] = {"off","eth","wifi","ppp","rndis","ecm"};
    return m >= WAN_NONE && m <= WAN_ECM ? names[m] : "off";
}
static inline wan_mode_t wan_parse(const char *name) {
    if (name) for (int i = 0; i <= WAN_ECM; ++i)
        if (!strcmp(name, wan_name(i))) return (wan_mode_t)i;
    return (wan_mode_t)255;
}
static inline bool wan_config_valid(wan_mode_t mode, wan_mode_t backup) {
    return mode >= WAN_ETH && mode <= WAN_ECM &&
        (backup == WAN_NONE || (mode == WAN_ETH && backup >= WAN_PPP && backup <= WAN_ECM));
}

typedef struct { uint8_t success, failures; } health_t;
static inline void record_probe(health_t *h, bool ok) {
    h->failures = ok ? 0 : (h->failures < 255 ? h->failures + 1 : 255);
    h->success = !ok ? 0 : (h->success < 255 ? h->success + 1 : 255);
}
// Link loss switches immediately. Internet-only faults require independent
// samples. A broken standby must never displace a usable primary.
static inline int preferred_link(int active, bool primary, bool backup, health_t a, health_t b) {
    if (!primary) return backup ? 1 : -1;
    if (!backup) return 0;
    if (active == 1) return a.success >= 3 || (b.failures >= 3 && a.success) ? 0 : 1;
    return a.failures >= 3 && b.success ? 1 : 0;
}

// A VPN outage must not prevent a local DHCP lease and access to the panel.
static inline bool dhcp_broadcast(const uint8_t *ip, size_t len)
{
    if (len < 28 || ip[0]>>4!=4 || ip[9]!=17 || (ip[6]&0x1f) || ip[7]) return false;
    if (ip[16]!=255 || ip[17]!=255 || ip[18]!=255 || ip[19]!=255) return false;
    unsigned header=(ip[0]&15)*4u;
    return header>=20 && len>=header+8 && !ip[header] && ip[header+1]==68 &&
           !ip[header+2] && ip[header+3]==67;
}

static inline bool guest_destination(uint32_t ip) {
    // Host order. The guest is allowed to reach public unicast destinations.
    uint8_t first = ip >> 24;
    return first && first != 10 && first != 127 && first < 224 &&
        (ip >> 20) != 0xac1 && (ip >> 16) != 0xc0a8 &&
        (ip >> 16) != 0xa9fe && (ip >> 22) != 0x191 &&
        (ip >> 17) != 0x6309; // 198.18.0.0/15
}
