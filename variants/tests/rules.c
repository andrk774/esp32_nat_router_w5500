#include "rules.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    router_profile_t p = {0};
    assert(!profile_valid(&p, false));
    assert(!profile_valid(&p, true));
    strcpy(p.ap_ssid, "RouterBox");
    strcpy(p.ap_key, "fixture-only");
    assert(profile_valid(&p, false));
    assert(!profile_valid(&p, true));
    strcpy(p.wan_ssid, "Upstream");
    strcpy(p.wan_key, "00000000");
    assert(profile_valid(&p, true));
    assert(!profile_valid(&p, false));
    strcpy(p.wan_key, p.ap_key);
    assert(!profile_valid(&p, true));
    strcpy(p.wan_key, "00000000");
    strcpy(p.wan_ssid, p.ap_ssid);
    assert(!profile_valid(&p, true));
    memset(p.wan_ssid, 's', 32);
    memset(p.ap_key, 'x', 63);
    assert(profile_valid(&p, true));
    p.ap_key[63] = 'x';
    assert(!profile_valid(&p, true));
    p.ap_key[63] = 0;
    p.wan_ssid[32] = 's';
    assert(!profile_valid(&p, true));
    p.wan_ssid[32] = 0;
    p.ap_key[3] = '\n';
    assert(!profile_valid(&p, true));
    strcpy(p.ap_key, "too-short");
    assert(!profile_valid(&p, true));

    // Addresses in host order. An upstream /16 or /25 must not overlap the AP.
    assert(lan_gateway(0x0a000003, 0xffffff00) == 0xc0a80401);
    assert(lan_gateway(0xc0a804fd, 0xffffff80) == 0x0a2a0001);
    assert(lan_gateway(0xc0a80020, 0xffff0000) == 0x0a2a0001);
    assert(lan_gateway(0xc0a80520, 0xffffff00) == 0xc0a80401);
    assert(!lan_gateway(0, 0xffffff00));
    assert(!lan_gateway(0x0a000003, 0));
    assert(!lan_gateway(0x0a000003, 0xff00ff00));
    assert(retry_seconds(0) == 1);
    assert(retry_seconds(1) == 2);
    assert(retry_seconds(16) == 30);
    assert(retry_seconds(30) == 30);
    // IP input is checked before lwIP rewrites return packets using NAPT.
    const uint32_t lan = 0xc0a80401, wan = 0x0a000005;
    unsigned char packet[40] = {0x45, 0, 0, 40, 0, 0, 0, 0, 64, 6,
                                0, 0, 192, 168, 4, 2, 10, 0, 0, 5};
    assert(ipv4_allowed(packet, sizeof(packet), lan, true, true));
    assert(!ipv4_allowed(packet, sizeof(packet), lan, true, false));
    assert(!ipv4_allowed(packet, 18, lan, true, true));
    assert(!ipv4_allowed(packet, 37, lan, true, true));
    packet[6] = 0x20;
    assert(!ipv4_allowed(packet, sizeof(packet), lan, true, true));
    packet[6] = 0;
    packet[14] = 9;
    assert(!ipv4_allowed(packet, sizeof(packet), lan, true, true));
    assert(ipv4_allowed(packet, sizeof(packet), wan, false, true));
    packet[16] = 192;
    packet[17] = 168;
    packet[18] = 4;
    assert(!ipv4_allowed(packet, sizeof(packet), wan, false, true));
    packet[9] = 17;
    packet[21] = 67;
    packet[23] = 68;
    assert(ipv4_allowed(packet, sizeof(packet), 0, false, false));
    memset(&packet[12], 0, 4);
    memset(&packet[16], 255, 4);
    packet[21] = 68;
    packet[23] = 67;
    assert(ipv4_allowed(packet, sizeof(packet), lan, true, true));
    assert(!ipv4_allowed(packet, sizeof(packet), lan, true, false));
    puts("RouterBox Mini and Pro firmware rules passed");
}
